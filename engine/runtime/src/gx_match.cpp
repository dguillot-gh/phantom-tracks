#include "gx_match.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ntr::gx {

namespace {

// Whether the whole matrix load at e[i] is the identity.
bool loads_identity(const std::vector<Entry>& e, size_t i) {
    const size_t w = e[i].op == 0x16 ? 4 : 3, n = size_t(entry_count(e[i].op));
    if (i + n > e.size()) return false;
    for (size_t k = 0; k < n; k++)
        if (e[i + k].param != (k / w == k % w ? 0x1000u : 0u)) return false;
    return true;
}

size_t camera_load(const std::vector<Entry>& e);

// Where each chunk's first vertex list stands in the world: the position matrix there, the camera (camera_load) taken
// out. The matrix stack is followed as the DS does; a chunk drawn with a matrix from before
// the stream has no place. Nor has any when that load is not kept (stored or pushed) before something is drawn or
// loaded: it is then a thing's own matrix, not a camera (sprites).
void place(const std::vector<Entry>& e, std::vector<Chunk>& c) {
    struct M {
        double r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        double t[3] = {0, 0, 0};
        bool known = false;
    };
    M pos, inv;  // (inv: the camera's inverse)
    std::array<M, 32> stack;
    const size_t cam = camera_load(e);
    bool camera = false, kept = false;
    int sp = 0;
    uint32_t mode = 0;
    size_t k = 0;  // the chunk being read
    const auto fx = [&](size_t i) { return int32_t(e[i].param) / 4096.0; };
    // pos = (r, t) pos: a point goes through the new matrix first.
    const auto mult = [&](const double* r, const double* t) {
        const M p = pos;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                pos.r[i * 3 + j] = r[i * 3] * p.r[j] + r[i * 3 + 1] * p.r[3 + j] + r[i * 3 + 2] * p.r[6 + j];
        for (int j = 0; j < 3; j++) pos.t[j] = t[0] * p.r[j] + t[1] * p.r[3 + j] + t[2] * p.r[6 + j] + p.t[j];
    };
    static constexpr double kOne[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    // Where the matrix in effect stands in the world.
    const auto stands = [&](int b) {
        return float(pos.t[0] * inv.r[b] + pos.t[1] * inv.r[3 + b] + pos.t[2] * inv.r[6 + b] + inv.t[b]);
    };
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = size_t(entry_count(op));
        if (i + n > e.size()) return;
        while (k + 1 < c.size() && c[k + 1].first <= i) k++;
        if (op == 0x10) mode = e[i].param & 3;
        if (camera && !kept && (op == 0x40 || op == 0x15 || op == 0x16 || op == 0x17)) return;
        if (op == 0x40 && pos.known && camera && !c[k].placed) {
            Chunk& x = c[k];
            x.placed = true;
            for (int a = 0; a < 3; a++)
                for (int b = 0; b < 3; b++)
                    x.world_linear[size_t(a * 3 + b)] = float(pos.r[a * 3] * inv.r[b] + pos.r[a * 3 + 1] * inv.r[3 + b] +
                                                              pos.r[a * 3 + 2] * inv.r[6 + b]);
            for (int b = 0; b < 3; b++) x.world[size_t(b)] = stands(b);
        }
        if (op == 0x13 && (mode == 1 || mode == 2) && pos.known && camera && kept && !c[k].head && !c[k].sets_up) {
            c[k].sets_up = true;
            for (int b = 0; b < 3; b++) c[k].root[size_t(b)] = stands(b);
        }
        if (is_matrix_op(op) && (mode == 1 || mode == 2)) {
            double r[9], t[3] = {0, 0, 0};
            switch (op) {
            case 0x11:
                kept |= camera;
                stack[size_t(sp & 31)] = pos;
                sp = std::min(sp + 1, 31);
                break;
            case 0x12:
                sp = std::clamp(sp - (int32_t(e[i].param << 26) >> 26), 0, 31);
                pos = stack[size_t(sp)];
                break;
            case 0x13: kept |= camera, stack[e[i].param & 31] = pos; break;
            case 0x14: pos = stack[e[i].param & 31]; break;
            case 0x15: pos = M{}, pos.known = true; break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: {
                const size_t w = op == 0x16 || op == 0x18 ? 4 : 3;
                for (size_t a = 0; a < 3; a++)
                    for (size_t b = 0; b < 3; b++) r[a * 3 + b] = fx(i + a * w + b);
                if (op != 0x1A)
                    for (size_t b = 0; b < 3; b++) t[b] = fx(i + 3 * w + b);
                if (op > 0x17) {
                    mult(r, t);
                    break;
                }
                std::copy(r, r + 9, pos.r), std::copy(t, t + 3, pos.t);
                pos.known = true;
                if (camera || i != cam) break;
                const double d = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) +
                                 r[2] * (r[3] * r[7] - r[4] * r[6]);
                if (std::abs(d) < 1e-9) return;
                for (int a = 0; a < 3; a++)
                    for (int b = 0; b < 3; b++) {
                        const int a1 = (a + 1) % 3, a2 = (a + 2) % 3, b1 = (b + 1) % 3, b2 = (b + 2) % 3;
                        inv.r[b * 3 + a] = (r[a1 * 3 + b1] * r[a2 * 3 + b2] - r[a1 * 3 + b2] * r[a2 * 3 + b1]) / d;
                    }
                for (int b = 0; b < 3; b++) inv.t[b] = -(t[0] * inv.r[b] + t[1] * inv.r[3 + b] + t[2] * inv.r[6 + b]);
                camera = true;
                break;
            }
            case 0x1B:
                for (size_t a = 0; a < 3; a++)
                    for (size_t b = 0; b < 3; b++) pos.r[a * 3 + b] *= fx(i + a);
                break;
            case 0x1C:
                for (size_t b = 0; b < 3; b++) t[b] = fx(i + b);
                mult(kOne, t);
                break;
            default: break;
            }
        }
        i += n;
    }
}

}  // namespace

std::vector<Chunk> chunks(const std::vector<Entry>& e) {
    std::vector<Chunk> out;
    uint8_t prev_op = 0;
    uint32_t mode = 0;
    uint64_t h = 0, g = 0;
    uint32_t attr = 0, tex = 0, pal = 0;  // (as the next vertex list is drawn with)
    // Attributes, colours and texture coordinates since the chunk's last vertex: its own only if another vertex follows.
    std::vector<std::pair<uint8_t, size_t>> later;
    const auto sets_state = [](uint8_t op) {
        return op == 0x00 || (op >= 0x20 && op <= 0x22) || (op >= 0x29 && op <= 0x2B) || op == 0x30 || op == 0x31;
    };
    struct Pose {
        double lin[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        double t[3] = {0, 0, 0};
    };
    Pose pose;
    const auto store_pose = [&](Chunk& c) {
        if (!c.has_pose) return;
        for (int k = 0; k < 9; k++)
            c.linear[k] = int32_t(std::clamp<int64_t>(std::llround(pose.lin[k] * 4096.0), int64_t(-2147483647LL - 1), int64_t(2147483647LL)));
        c.tx = std::llround(pose.t[0] * 4096.0);
        c.ty = std::llround(pose.t[1] * 4096.0);
        c.tz = std::llround(pose.t[2] * 4096.0);
    };
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = std::min<size_t>(entry_count(op), e.size() - i);
        // Split after store/push/identity (0x13/0x11/0x15) so camera setup stays separate from the first object and
        // trailing matrix cleanup after an object doesn't leak into the next object's key. Keep SWAP_BUFFERS (0x50)
        // in its own chunk so the last object keeps the same key as earlier instances.
        // A whole matrix loaded once the chunk has drawn is the next thing's, whatever matrix work came between (Phantom
        // Hourglass scales the last matrix once more before the first shadow, which was a part of the room then).
        const bool starts = op == 0x10 || op == 0x12 || op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17;
        if (out.empty() || op == 0x50 ||
            ((op == 0x16 || op == 0x17) && mode != 3 && out.back().head) ||
            (starts && (!is_matrix_op(prev_op) || prev_op == 0x13 || prev_op == 0x11 || prev_op == 0x15))) {
            if (!out.empty()) store_pose(out.back());
            out.push_back({});
            out.back().first = i;
            out.back().model = out.back().look = 1469598103934665603ull;
            later.clear();
            h = 1469598103934665603ull;
            g = h;
            pose = Pose{};
        }
        const auto mix = [&](uint64_t& x, uint64_t v) {
            x ^= v;
            x *= 1099511628211ull;
        };
        const auto mix_op = [&](uint8_t v) {
            mix(h, v);
            if (v != 0x50) mix(g, v);  // (the last object, before the flush, has the same shape as the others)
        };
        // What the lists are drawn with, not what the commands in the chunk say: those after its last list are for the
        // next thing. (With those in its key, a puff of smoke got another key when the puff drawn after it was gone.)
        if (out.back().head && sets_state(op)) {
            later.push_back({op, i - out.back().first});
        } else {
            if (!later.empty() && (op == 0x40 || (op >= 0x23 && op <= 0x28))) {
                for (const auto& [o, at] : later) mix_op(o), mix_op(uint8_t(at)), mix_op(uint8_t(at >> 8));
                later.clear();
            }
            mix_op(op);
        }
        if (op == 0x10) {
            mode = e[i].param & 3;
            mix(h, e[i].param);
            mix(g, e[i].param);
        } else if (op == 0x2A) {
            tex = e[i].param;
        } else if (op == 0x2B) {
            pal = e[i].param;
        } else if (op == 0x29) {
            attr = e[i].param & 0xFF3F;  // without the alpha and polygon ID, nor which sides are drawn: a train's track
                                         // changes that as it nears, and unpaired it was under the ground for a moment
        } else if (op == 0x40) {
            for (const uint32_t v : {attr, tex, pal}) mix(h, v);
            mix(g, attr);
            mix(out.back().model, e[i].param);
            for (const uint32_t v : {attr, tex, pal, e[i].param}) mix(out.back().look, v);
            out.back().head = i + n - out.back().first;
        } else if (op >= 0x23 && op <= 0x28) {  // (positions)
            for (size_t k = 0; k < n; k++) mix(out.back().model, e[i + k].param), mix(out.back().look, e[i + k].param);
            out.back().head = i + n - out.back().first;
        }
        if (mode != 3 && is_matrix_op(op) && n == size_t(entry_count(op))) {
            const auto fx = [&](size_t k) { return int32_t(e[i + k].param) / 4096.0; };
            const auto mul_lin = [&](const double r[9]) {
                double next[9]{};
                for (int row = 0; row < 3; row++)
                    for (int col = 0; col < 3; col++)
                        for (int k = 0; k < 3; k++) next[row * 3 + col] += r[row * 3 + k] * pose.lin[k * 3 + col];
                for (int k = 0; k < 9; k++) pose.lin[k] = next[k];
            };
            const auto add_trans = [&](double x, double y, double z) {
                for (int k = 0; k < 3; k++) pose.t[k] += x * pose.lin[k] + y * pose.lin[3 + k] + z * pose.lin[6 + k];
            };
            switch (op) {
            case 0x15:
                pose = Pose{};
                break;
            case 0x16: {
                const double r[9] = {fx(0), fx(1), fx(2), fx(4), fx(5), fx(6), fx(8), fx(9), fx(10)};
                for (int k = 0; k < 9; k++) pose.lin[k] = r[k];
                pose.t[0] = fx(12); pose.t[1] = fx(13); pose.t[2] = fx(14);
                out.back().has_pose = true;
                break;
            }
            case 0x17: {
                for (int k = 0; k < 9; k++) pose.lin[k] = fx(k);
                pose.t[0] = fx(9); pose.t[1] = fx(10); pose.t[2] = fx(11);
                out.back().has_pose = true;
                break;
            }
            case 0x18: {
                const double r[9] = {fx(0), fx(1), fx(2), fx(4), fx(5), fx(6), fx(8), fx(9), fx(10)};
                add_trans(fx(12), fx(13), fx(14));
                mul_lin(r);
                out.back().has_pose = true;
                break;
            }
            case 0x19: {
                const double r[9] = {fx(0), fx(1), fx(2), fx(3), fx(4), fx(5), fx(6), fx(7), fx(8)};
                add_trans(fx(9), fx(10), fx(11));
                mul_lin(r);
                out.back().has_pose = true;
                break;
            }
            case 0x1A: {
                const double r[9] = {fx(0), fx(1), fx(2), fx(3), fx(4), fx(5), fx(6), fx(7), fx(8)};
                mul_lin(r);
                out.back().has_pose = true;
                break;
            }
            case 0x1B: {
                const double s[3] = {fx(0), fx(1), fx(2)};
                for (int row = 0; row < 3; row++)
                    for (int col = 0; col < 3; col++) pose.lin[row * 3 + col] *= s[row];
                out.back().has_pose = true;
                break;
            }
            case 0x1C:
                add_trans(fx(0), fx(1), fx(2));
                out.back().has_pose = true;
                break;
            default:
                break;
            }
        }
        out.back().key = h;
        out.back().shape = g;
        out.back().entries += n;
        prev_op = op;
        i += n;
    }
    if (!out.empty()) store_pose(out.back());
    place(e, out);
    return out;
}

double world_distance(const Chunk& x, const Chunk& y) {
    double w = 0;
    for (size_t k = 0; k < 3; k++) w = std::max(w, double(std::abs(x.world[k] - y.world[k])));
    return w;
}

// Things move less than this between two scenes (units). Measured in both games, on foot, by train, sailing, throwing
// and firing the cannon: some 50,000 steps, the fastest steady one 0.85. Pairs further apart were two objects.
constexpr double kMaxStep = 1.0;
constexpr double kStandsStill = 0.05;

std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<std::pair<size_t, size_t>> out;
    if (n == 0 || m == 0) return out;
    std::unordered_map<uint64_t, uint32_t> cnt_a, cnt_b;
    cnt_a.reserve(n);
    cnt_b.reserve(m);
    for (const Chunk& c : a) cnt_a[c.key]++;
    for (const Chunk& c : b) cnt_b[c.key]++;

    // Distance between two chunks in translation units (1.19.12), scaling linear delta so 0x800 == 0x10000: in the world
    // when both have a place there. (Their own matrices may hold the camera: when it turns, those of a row of trees all
    // move by more than the trees stand apart.) A matrix that did not change at all is no distance: it stays on screen.
    const auto chunk_dist = [&](const Chunk& x, const Chunk& y) -> int64_t {
        int64_t d = std::max({std::abs(x.tx - y.tx), std::abs(x.ty - y.ty), std::abs(x.tz - y.tz)});
        for (size_t k = 0; k < 9; k++) d = std::max<int64_t>(d, std::abs(int64_t(x.linear[k]) - y.linear[k]) * 32);
        if (d == 0 || !x.placed || !y.placed) return d;
        // (the place first: a puff of smoke that grows is still nearest to itself, not to a neighbour of its size)
        double turn = 0;
        for (size_t k = 0; k < 9; k++) turn = std::max(turn, double(std::abs(x.world_linear[k] - y.world_linear[k])));
        return int64_t(std::min(world_distance(x, y) + turn, 1e9) * 4096.0);
    };
    // Whether two chunks stand too far apart in the world to be one object that moved between two scenes: one thing went
    // out of view as another of the same model came in (trees along the track). Paired, the one slid to the other.
    // So do two of a kind whose vertices differ (puffs of smoke are a few flat pictures), unless they stand still or
    // neither's vertices are in the other scene: a mesh that changes shape.
    std::unordered_set<uint64_t> models_a, models_b;
    for (const Chunk& c : a) models_a.insert(c.key ^ c.model);
    for (const Chunk& c : b) models_b.insert(c.key ^ c.model);
    // Nor is it one that moved when another of the same model stood just where it is now, or stands where it was: two
    // that stand still. The first tree of a wood is drawn with the camera's load (another key); as it went out of view
    // the next one, less than a step away, became the first, and slid there from the place of the one that was gone.
    std::unordered_multimap<uint64_t, size_t> stand_a, stand_b;
    for (size_t i = 0; i < n; i++)
        if (a[i].placed && a[i].head) stand_a.insert({a[i].model, i});
    for (size_t j = 0; j < m; j++)
        if (b[j].placed && b[j].head) stand_b.insert({b[j].model, j});
    const auto stands_there = [](const std::unordered_multimap<uint64_t, size_t>& by, const std::vector<Chunk>& c,
                                 const Chunk& here) {
        constexpr double kExact = 0.004;  // (units: the rounding of the camera taken out)
        const auto [lo, hi] = by.equal_range(here.model);
        return std::any_of(lo, hi, [&](const auto& it) {
            const Chunk& o = c[it.second];
            if (world_distance(o, here) > kExact) return false;
            for (size_t k = 0; k < 9; k++)
                if (std::abs(o.world_linear[k] - here.world_linear[k]) > kExact) return false;
            return true;
        });
    };
    // (Each asked at most once a chunk: every pair asks, and looking goes through all of the model.)
    std::vector<int8_t> taken(m, -1), stayed(n, -1);  // by b's chunk, by a's: -1 not asked yet
    const auto taken_before = [&](size_t j) {
        if (taken[j] < 0) taken[j] = stands_there(stand_a, a, b[j]);
        return taken[j] != 0;
    };
    const auto stays_after = [&](size_t i) {
        if (stayed[i] < 0) stayed[i] = stands_there(stand_b, b, a[i]);
        return stayed[i] != 0;
    };
    const auto apart = [&](size_t i, size_t j) {
        const Chunk &x = a[i], &y = b[j];
        // (Skeletons are written alike: as one figure went out of view, the next one's was blended with it, and she was
        // drawn half way between the two for a picture.)
        if (x.sets_up && y.sets_up)
            for (size_t k = 0; k < 3; k++)
                if (std::abs(x.root[k] - y.root[k]) > kMaxStep + 0.001) return true;
        if (!x.placed || !y.placed) return false;
        const double d = world_distance(x, y);
        if (d <= kStandsStill || chunk_dist(x, y) == 0) return false;
        if (d <= kMaxStep && x.model == y.model && (taken_before(j) || stays_after(i))) return true;
        return d > kMaxStep + 0.001 ||
               (x.model != y.model && (models_b.count(x.key ^ x.model) || models_a.count(y.key ^ y.model)));
    };

    // When a key appears more than once (e.g. identical grass tufts), track each chunk's closest pose candidate across
    // the other scene so frustum culling/spawning does not shift every remaining tuft to its neighbor.
    constexpr int64_t kMaxRepeatedDist = 0x10000;  // 16 units (kJumpTranslation)
    constexpr int64_t kNearBestMargin = 0x80;      // 1/32 unit tolerance
    std::unordered_map<uint64_t, std::vector<size_t>> idx_a, idx_b;
    for (size_t i = 0; i < n; i++)
        if (cnt_a[a[i].key] > 1 || cnt_b[a[i].key] > 1) idx_a[a[i].key].push_back(i);
    for (size_t j = 0; j < m; j++)
        if (cnt_a[b[j].key] > 1 || cnt_b[b[j].key] > 1) idx_b[b[j].key].push_back(j);

    std::vector<int64_t> best_a(n, INT64_MAX), best_b(m, INT64_MAX);
    for (const auto& [key, ia_list] : idx_a) {
        const auto it = idx_b.find(key);
        if (it == idx_b.end()) continue;
        for (size_t i : ia_list) {
            if (!a[i].has_pose) continue;
            for (size_t j : it->second) {
                if (!b[j].has_pose) continue;
                const int64_t d = chunk_dist(a[i], b[j]);
                if (d < best_a[i]) best_a[i] = d;
                if (d < best_b[j]) best_b[j] = d;
            }
        }
    }

    const auto match_weight = [&](size_t i, size_t j) -> uint32_t {
        if (a[i].key != b[j].key || apart(i, j)) return 0;
        const uint32_t entries = std::max<uint32_t>(1u, uint32_t(b[j].entries));
        if (!(cnt_a[a[i].key] > 1 || cnt_b[a[i].key] > 1) || !a[i].has_pose || !b[j].has_pose) return entries << 11;
        const int64_t d = chunk_dist(a[i], b[j]);
        if (d > kMaxRepeatedDist) return 0;
        const int64_t lim_a = best_a[i] + (best_a[i] >> 2) + kNearBestMargin;
        const int64_t lim_b = best_b[j] + (best_b[j] >> 2) + kNearBestMargin;
        if (d > lim_a || d > lim_b) return 0;
        const uint32_t pen = std::min<uint32_t>(uint32_t(d >> 6), 1023u);
        return (entries << 11) - pen;
    };

    if (n == m) {
        bool exact = true;
        for (size_t k = 0; k < n && exact; k++)
            exact = match_weight(k, k) > 0;
        if (exact) {
            out.reserve(n);
            for (size_t k = 0; k < n; k++) out.push_back({k, k});
            return out;
        }
    }

    if (n * m > 16'000'000) return out;
    std::vector<uint32_t> dp((n + 1) * (m + 1), 0);  // dp[i][j]: weighted entries matched in a[i..], b[j..]
    const auto at = [&](size_t i, size_t j) -> uint32_t& { return dp[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;) {
            uint32_t best = std::max(at(i + 1, j), at(i, j + 1));
            if (const uint32_t w = match_weight(i, j); w > 0) best = std::max(best, at(i + 1, j + 1) + w);
            at(i, j) = best;
        }
    for (size_t i = 0, j = 0; i < n && j < m;) {
        const uint32_t w = match_weight(i, j);
        if (w > 0 && at(i, j) == at(i + 1, j + 1) + w) {
            out.push_back({i, j});
            ++i, ++j;
        } else if (at(i + 1, j) >= at(i, j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    return out;
}
bool same_opcodes(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const Entry& x, const Entry& y) { return x.op == y.op; });
}

namespace {

// Matrix parameters are 1.19.12 fixed point. A matrix command whose parameters move further than this between two
// scenes jumped rather than moved (a camera cut, a teleport): it is not blended.
constexpr int32_t kJumpLinear = 0x800;         // 0.5 in a rotation/scale element
constexpr int32_t kJumpTranslation = 0x10000;  // 16 units

// Whether the matrix command starting at a[ia] / b[ib] jumped. With `outside_3x3`, only the parameters outside its
// 3x3 part are checked (the translation, and the w column of a 4x4), for when that part is blended as a rotation.
bool jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib, bool outside_3x3 = false) {
    const uint8_t op = b[ib].op;
    const int n = entry_count(op);
    for (int k = 0; k < n; k++) {
        const bool in_3x3 = (op == 0x16 || op == 0x18) ? k < 12 && k % 4 != 3 : (op >= 0x17 && op <= 0x1A) && k < 9;
        if (outside_3x3 && in_3x3) continue;
        const int64_t d = int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param);
        // The translation row: the last three parameters of 4x4 (before w) and 4x3 loads/multiplies, and translate.
        const bool translation = op == 0x1C || ((op == 0x17 || op == 0x19) && k >= 9) ||
                                 ((op == 0x16 || op == 0x18) && k >= 12 && k < 15);
        if (std::abs(d) > (translation ? kJumpTranslation : kJumpLinear)) return true;
    }
    return false;
}

// The camera: the first matrix load in position mode (a change of the projection is checked on its own:
// projection_jumped). Not an identity, when the next other load is one the scene loads again (as it does the camera, for
// each layer): Spirit Tracks loads an identity first in the tunnels a boss chases the train through, and with that for
// the camera nothing had a place in the world there, no cut was seen, and the track, a mesh a length longer or shorter
// every few scenes, stood still for those while the ground over it moved.
size_t camera_load(const std::vector<Entry>& e) {
    uint32_t mode = 0;
    size_t first = SIZE_MAX, next = SIZE_MAX;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) mode = e[i].param & 3;
        if ((e[i].op != 0x16 && e[i].op != 0x17) || (mode != 1 && mode != 2)) continue;
        if (first == SIZE_MAX) {
            if (!loads_identity(e, i)) return i;
            first = i;
        } else if (next == SIZE_MAX) {
            if (!loads_identity(e, i)) next = i;
        } else if (const size_t n = size_t(entry_count(e[i].op)); e[i].op == e[next].op && i + n <= e.size() &&
                   std::equal(e.begin() + ptrdiff_t(i), e.begin() + ptrdiff_t(i + n), e.begin() + ptrdiff_t(next),
                              [](const Entry& x, const Entry& y) { return x.param == y.param; })) {
            return next;
        }
    }
    return first;
}

// The projection: the first matrix load in projection mode.
size_t projection_load(const std::vector<Entry>& e) {
    uint32_t mode = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) mode = e[i].param & 3;
        if ((e[i].op == 0x16 || e[i].op == 0x17) && mode == 0) return i;
    }
    return SIZE_MAX;
}

// A projection whose shape changed between two scenes is a cut, not a move: its aspect (the widescreen hooks of
// Phantom Hourglass and Spirit Tracks widen the game's projection, and switching widescreen changes it), or its field of
// view by more than a quarter (a different camera). A slow zoom is blended like any matrix.
constexpr double kJumpAspect = 0.01;
constexpr double kJumpFov = 0.25;
bool projection_jumped(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    const size_t pa = projection_load(a), pb = projection_load(b);
    if (pa == SIZE_MAX || pb == SIZE_MAX || a[pa].op != b[pb].op) return false;
    const size_t n = size_t(entry_count(b[pb].op));
    if (pa + n > a.size() || pb + n > b.size()) return false;
    const size_t yy = b[pb].op == 0x16 ? 5 : 4;  // [1][1] (rows of 4 in a 4x4 load, of 3 in a 4x3 one); [0][0] is first
    const double xa = int32_t(a[pa].param), ya = int32_t(a[pa + yy].param);
    const double xb = int32_t(b[pb].param), yb = int32_t(b[pb + yy].param);
    if (xa == xb && ya == yb) return false;
    if (xa == 0 || ya == 0 || xb == 0 || yb == 0) return true;
    return std::abs((xb / yb) / (xa / ya) - 1) > kJumpAspect || std::abs(yb / ya - 1) > kJumpFov;
}

// Rotations are blended along the shortest arc (element-wise blending shrinks a turning object: by 3.4% at the
// midpoint of a 30-degree turn). A turn further than this between two scenes is a snap, not a turn: near 180 degrees
// the direction is ambiguous anyway.
constexpr double kJumpAngle = 120.0 * 3.14159265358979323846 / 180.0;
// The stretch part of a matrix (scale and shear) jumped if an element moved further than this.
constexpr double kJumpStretch = 0.5;

using Mat3 = std::array<std::array<double, 3>, 3>;

double det(const Mat3& m) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

Mat3 mul(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}

Mat3 transpose(const Mat3& m) {
    Mat3 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i][j] = m[j][i];
    return r;
}

bool invert(const Mat3& m, Mat3& out) {
    const double d = det(m);
    if (std::abs(d) < 1e-12) return false;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            out[j][i] = (m[i1][j1] * m[i2][j2] - m[i1][j2] * m[i2][j1]) / d;
        }
    return true;
}

// Row vector times matrix (the DS's convention: a point p is drawn at p M + t).
std::array<double, 3> vec_mul(const std::array<double, 3>& v, const Mat3& m) {
    std::array<double, 3> r{};
    for (int j = 0; j < 3; j++) r[j] = v[0] * m[0][j] + v[1] * m[1][j] + v[2] * m[2][j];
    return r;
}

struct Affine {
    Mat3 r{};
    std::array<double, 3> t{};
};

bool read_affine(const std::vector<Entry>& e, size_t i, Affine& m) {
    const uint8_t op = e[i].op;
    int rows[3];
    int trans;
    if (op == 0x16) rows[0] = 0, rows[1] = 4, rows[2] = 8, trans = 12;
    else if (op == 0x17) rows[0] = 0, rows[1] = 3, rows[2] = 6, trans = 9;
    else return false;
    for (int k = 0; k < 3; k++) {
        for (int c = 0; c < 3; c++) m.r[k][c] = int32_t(e[i + rows[k] + c].param) / 4096.0;
        m.t[k] = int32_t(e[i + trans + k].param) / 4096.0;
    }
    return true;
}

bool inverse(const Affine& x, Affine& m) {
    if (!invert(x.r, m.r)) return false;
    m.t = vec_mul(x.t, m.r);
    for (double& v : m.t) v = -v;
    return true;
}

// Whether the camera loaded at a[ia] / b[ib] jumped (a cut): far from the world's origin, a camera turning moves its
// loaded translation (where the world's origin is in the view) by distance * angle, so checking it directly triggers
// false cuts. Check the 3x3 part (and 4x4 w column) plus how far a's eye moved as b sees it (identical to jumped()
// when the camera does not turn). From jeremie84tr/spirit-tracks-recomp (PR #273).
bool camera_jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib) {
    const uint8_t op = b[ib].op;
    if (a[ia].op != op || (op != 0x16 && op != 0x17)) return jumped(a, ia, b, ib);
    const int n = entry_count(op);
    if (ia + size_t(n) > a.size() || ib + size_t(n) > b.size()) return true;
    const int trans = op == 0x16 ? 12 : 9;
    for (int k = 0; k < n; k++) {
        if (k >= trans && k < trans + 3) continue;
        const int64_t d = int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param);
        if (std::abs(d) > kJumpLinear) return true;
    }
    Affine ma, mb, ia_inv;
    if (!read_affine(a, ia, ma) || !read_affine(b, ib, mb) || !inverse(ma, ia_inv)) return jumped(a, ia, b, ib);
    const std::array<double, 3> moved = vec_mul(ia_inv.t, mb.r);
    const double limit = kJumpTranslation / 4096.0;
    for (int k = 0; k < 3; k++)
        if (std::abs(moved[k] + mb.t[k]) > limit) return true;
    // Another shot from close by: the eye itself went further in one step than a moving camera does (up to 4 units; one
    // that turns on the spot, as in fishing, hardly moves), or as far and turned as well.
    Affine ib_inv;
    if (!inverse(mb, ib_inv)) return false;
    double way = 0, turned = 0;
    for (int k = 0; k < 3; k++) {
        way += (ib_inv.t[k] - ia_inv.t[k]) * (ib_inv.t[k] - ia_inv.t[k]);
        for (int j = 0; j < 3; j++) turned += (mb.r[k][j] - ma.r[k][j]) * (mb.r[k][j] - ma.r[k][j]);
    }
    constexpr double kEyeStep = 5.0, kEyeStepTurning = 3.0, kTurn = 0.123;  // (kTurn: 5 degrees)
    return way > kEyeStep * kEyeStep || (way > kEyeStepTurning * kEyeStepTurning && turned > kTurn * kTurn);
}

using Mat4 = std::array<std::array<double, 4>, 4>;

Mat4 identity4() {
    Mat4 m{};
    for (int i = 0; i < 4; i++) m[i][i] = 1;
    return m;
}

Mat4 mul4(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}

struct Draw {
    size_t index = 0;
    Mat4 pos{};
    std::array<double, 3> view{};
    double x = 0, y = 0, w = 0;
};

inline bool is_position_op(uint8_t op) { return op >= 0x23 && op <= 0x28; }

// Projects the first vertex of each BEGIN_VTXS through the DS matrix stacks (for world positions and middle depth).
std::vector<Draw> draws(const std::vector<Entry>& e) {
    std::vector<Draw> out;
    Mat4 proj = identity4(), pos = identity4(), proj_saved = identity4();
    std::array<Mat4, 32> stack{};
    for (Mat4& s : stack) s = identity4();
    int sp = 0, mode = 0;
    std::array<int32_t, 3> v{};
    bool want = false;
    size_t begin = 0;
    const auto param = [&](size_t i) { return int32_t(e[i].param) / 4096.0; };
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = size_t(entry_count(op));
        if (i + n > e.size()) break;
        Mat4 m = identity4();
        bool load = false, mult = false;
        switch (op) {
        case 0x10: mode = int(e[i].param & 3); break;
        case 0x11:
            if (mode == 0) proj_saved = proj;
            else if (mode != 3) {
                stack[size_t(sp & 31)] = pos;
                sp = std::min(sp + 1, 31);
            }
            break;
        case 0x12:
            if (mode == 0) proj = proj_saved;
            else if (mode != 3) {
                int k = int(e[i].param & 63);
                if (k >= 32) k -= 64;
                sp = std::clamp(sp - k, 0, 31);
                pos = stack[size_t(sp)];
            }
            break;
        case 0x13:
            if (mode == 0) proj_saved = proj;
            else if (mode != 3) stack[e[i].param & 31] = pos;
            break;
        case 0x14:
            if (mode == 0) proj = proj_saved;
            else if (mode != 3) pos = stack[e[i].param & 31];
            break;
        case 0x15: load = true; break;
        case 0x16: case 0x18:
            for (size_t k = 0; k < 16; k++) m[k / 4][k % 4] = param(i + k);
            (op == 0x16 ? load : mult) = true;
            break;
        case 0x17: case 0x19:
            for (size_t k = 0; k < 12; k++) m[k / 3][k % 3] = param(i + k);
            (op == 0x17 ? load : mult) = true;
            break;
        case 0x1A:
            for (size_t k = 0; k < 9; k++) m[k / 3][k % 3] = param(i + k);
            mult = true;
            break;
        case 0x1B:
            m[0][0] = param(i), m[1][1] = param(i + 1), m[2][2] = param(i + 2);
            mult = true;
            break;
        case 0x1C:
            m[3][0] = param(i), m[3][1] = param(i + 1), m[3][2] = param(i + 2);
            mult = true;
            break;
        case 0x40:
            want = true;
            begin = i;
            break;
        case 0x23:
            v[0] = int32_t(int16_t(e[i].param & 0xFFFF));
            v[1] = int32_t(int16_t(e[i].param >> 16));
            v[2] = int32_t(int16_t(e[i + 1].param & 0xFFFF));
            break;
        case 0x24: {
            const uint32_t p = e[i].param;
            v[0] = int32_t(int16_t((p & 0x3FF) << 6)) >> 6;
            v[1] = int32_t(int16_t(((p >> 10) & 0x3FF) << 6)) >> 6;
            v[2] = int32_t(int16_t(((p >> 20) & 0x3FF) << 6)) >> 6;
            break;
        }
        case 0x25: v[0] = int16_t(e[i].param & 0xFFFF), v[1] = int16_t(e[i].param >> 16); break;
        case 0x26: v[0] = int16_t(e[i].param & 0xFFFF), v[2] = int16_t(e[i].param >> 16); break;
        case 0x27: v[1] = int16_t(e[i].param & 0xFFFF), v[2] = int16_t(e[i].param >> 16); break;
        case 0x28: {
            const uint32_t p = e[i].param;
            v[0] += int32_t(int16_t((p & 0x3FF) << 6)) >> 6;
            v[1] += int32_t(int16_t(((p >> 10) & 0x3FF) << 6)) >> 6;
            v[2] += int32_t(int16_t(((p >> 20) & 0x3FF) << 6)) >> 6;
            break;
        }
        default: break;
        }
        if (load || mult) {
            if (mode == 0) proj = load ? m : mul4(m, proj);
            else if (mode == 1 || mode == 2) pos = load ? m : mul4(m, pos);
        }
        if (want && is_position_op(op)) {
            want = false;
            const double p[4] = {v[0] / 4096.0, v[1] / 4096.0, v[2] / 4096.0, 1.0};
            const Mat4 clip = mul4(pos, proj);
            double vp[4] = {}, c[4] = {};
            for (int k = 0; k < 4; k++)
                for (int r = 0; r < 4; r++) {
                    vp[k] += p[r] * pos[r][k];
                    c[k] += p[r] * clip[r][k];
                }
            Draw d;
            d.index = begin;
            d.pos = pos;
            d.view = {vp[0], vp[1], vp[2]};
            d.w = c[3];
            if (c[3] > 0) {
                d.x = (c[0] / c[3] + 1) * 128;
                d.y = (1 - c[1] / c[3]) * 96;
            }
            out.push_back(d);
        }
        i += n;
    }
    return out;
}

double middle_depth(const std::vector<Entry>& e) {
    std::vector<double> z;
    for (const Draw& d : draws(e))
        if (d.w > 0 && std::abs(d.x - 128) < 43 && std::abs(d.y - 96) < 32) z.push_back(d.view[2]);
    if (z.empty()) return std::nan("");
    std::nth_element(z.begin(), z.begin() + long(z.size() / 2), z.end());
    return z[z.size() / 2];
}

Mat3 to_mat3(const double m[3][3]) {
    Mat3 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[size_t(i)][size_t(j)] = m[i][j];
    return r;
}

// A camera's eye and the point it looks at, `depth` ahead (depth < 0: the DS looks down -z), in the world.
bool eye_and_target(const Camera& c, double depth, std::array<double, 3>& eye, std::array<double, 3>& target) {
    Mat3 inv;
    if (!invert(to_mat3(c.r), inv)) return false;
    eye = vec_mul({-c.t[0], -c.t[1], -c.t[2]}, inv);
    const std::array<double, 3> f = vec_mul({0, 0, 1}, inv);
    for (size_t k = 0; k < 3; k++) target[k] = eye[k] + depth * f[k];
    return true;
}

double length(const std::array<double, 3>& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// The rotation of a matrix: the orthogonal factor of its polar decomposition, by Newton's iteration
// Q <- (Q + Q^-T) / 2. False for a degenerate matrix (an object scaled to nothing).
bool rotation_of(const Mat3& m, Mat3& q) {
    if (std::abs(det(m)) < 1e-9) return false;
    q = m;
    for (int it = 0; it < 30; it++) {
        const double d = det(q);
        if (std::abs(d) < 1e-12) return false;
        Mat3 inv_t{};  // the inverse transposed: the cofactor matrix over the determinant
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
                inv_t[i][j] = (q[i1][j1] * q[i2][j2] - q[i1][j2] * q[i2][j1]) / d;
            }
        double change = 0;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                const double v = (q[i][j] + inv_t[i][j]) / 2;
                change = std::max(change, std::abs(v - q[i][j]));
                q[i][j] = v;
            }
        if (change < 1e-12) return true;
    }
    return true;
}

using Quat = std::array<double, 4>;  // w, x, y, z

Quat to_quat(const Mat3& m) {
    Quat q;
    const double tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0) {
        const double s = std::sqrt(tr + 1) * 2;
        q = {s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double s = std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {(m[2][1] - m[1][2]) / s, s / 4, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const double s = std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s};
    } else {
        const double s = std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, s / 4};
    }
    return q;
}

Mat3 from_quat(const Quat& q) {
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    return {{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
             {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
             {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
}

// Where a matrix command keeps its 3x3 part: the parameter index of each row.
bool linear_rows(uint8_t op, int rows[3]) {
    switch (op) {
    case 0x16: case 0x18: rows[0] = 0, rows[1] = 4, rows[2] = 8; return true;           // 4x4
    case 0x17: case 0x19: case 0x1A: rows[0] = 0, rows[1] = 3, rows[2] = 6; return true;  // 4x3, 3x3
    default: return false;
    }
}

enum class Linear { Blended, Jumped, Unsupported };

// Blends the 3x3 part of the matrix command at a[ia] / out[ib] by fraction t from a: the rotation along the shortest
// arc, the rest (M = S R, with S the scale and shear) linearly. Unsupported when either matrix is degenerate or only
// one is mirrored; the caller then blends element-wise.
Linear blend_linear(const std::vector<Entry>& a, size_t ia, std::vector<Entry>& out, size_t ib, double t) {
    int rows[3];
    if (!linear_rows(out[ib].op, rows)) return Linear::Unsupported;
    Mat3 ma, mb;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            ma[r][k] = int32_t(a[ia + rows[r] + k].param) / 4096.0;
            mb[r][k] = int32_t(out[ib + rows[r] + k].param) / 4096.0;
        }
    Mat3 qa, qb;
    if (!rotation_of(ma, qa) || !rotation_of(mb, qb)) return Linear::Unsupported;
    const bool mirrored_a = det(qa) < 0, mirrored_b = det(qb) < 0;
    if (mirrored_a != mirrored_b) return Linear::Unsupported;
    if (mirrored_a) {  // a mirror is a rotation of the negated matrix (in 3D, negating flips the determinant)
        for (auto& row : qa)
            for (double& v : row) v = -v;
        for (auto& row : qb)
            for (double& v : row) v = -v;
    }
    // M = S R with S = M R^T; the sign of a mirror stays in S.
    const Mat3 sa = mul(ma, transpose(qa)), sb = mul(mb, transpose(qb));
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (std::abs(sb[i][j] - sa[i][j]) > kJumpStretch) return Linear::Jumped;
    Quat pa = to_quat(qa), pb = to_quat(qb);
    double dot = pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3];
    if (dot < 0) {  // the same rotation has two quaternions: take the one on the short way round
        for (double& v : pb) v = -v;
        dot = -dot;
    }
    const double angle = 2 * std::acos(std::min(1.0, dot));
    if (angle > kJumpAngle) return Linear::Jumped;
    Quat p;
    if (dot > 0.9999) {  // nearly the same rotation: a normalised lerp is exact enough
        for (int i = 0; i < 4; i++) p[i] = pa[i] + (pb[i] - pa[i]) * t;
    } else {
        const double half = std::acos(dot), s = std::sin(half);
        const double wa = std::sin((1 - t) * half) / s, wb = std::sin(t * half) / s;
        for (int i = 0; i < 4; i++) p[i] = pa[i] * wa + pb[i] * wb;
    }
    const double len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2] + p[3] * p[3]);
    for (double& v : p) v /= len;
    Mat3 s{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) s[i][j] = sa[i][j] + (sb[i][j] - sa[i][j]) * t;
    const Mat3 m = mul(s, from_quat(p));
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            const double v = std::round(m[r][k] * 4096.0);
            out[ib + rows[r] + k].param = uint32_t(int32_t(std::clamp(v, -2147483648.0, 2147483647.0)));
        }
    return Linear::Blended;
}

// ---- Halfway switching: what is in one scene only ----

// The matrix mode in effect before each entry (and after the last, at e.size()).
std::vector<uint8_t> modes_before(const std::vector<Entry>& e) {
    std::vector<uint8_t> m(e.size() + 1, 0);
    uint8_t cur = 0;
    for (size_t i = 0; i < e.size();) {
        const size_t n = std::min<size_t>(entry_count(e[i].op), e.size() - i);
        for (size_t k = 0; k < n; k++) m[i + k] = cur;
        if (e[i].op == 0x10) cur = uint8_t(e[i].param & 3);
        i += n;
    }
    m[e.size()] = cur;
    return m;
}

// The chunk each entry is in.
std::vector<size_t> chunk_of(const std::vector<Entry>& e, const std::vector<Chunk>& c) {
    std::vector<size_t> out(e.size(), SIZE_MAX);
    for (size_t k = 0; k < c.size(); k++)
        for (size_t i = c[k].first; i < c[k].first + c[k].entries && i < e.size(); i++) out[i] = k;
    return out;
}

// The last entry before `before` with opcode `op` (and, for 0x13, matrix slot `slot`); SIZE_MAX if none.
size_t last_before(const std::vector<Entry>& e, size_t before, uint8_t op, int slot = -1) {
    for (size_t i = std::min(before, e.size()); i-- > 0;)
        if (e[i].op == op && (slot < 0 || int(e[i].param & 0x1F) == slot)) return i;
    return SIZE_MAX;
}

// Vertex lists: from a BEGIN_VTXS to its last vertex (END_VTXS is optional on the DS: a list runs to the next BEGIN),
// as entry ranges. Positions sent outside any list (a list begun before the stream) make a list from the first entry.
struct VertexList {
    size_t first, last;  // the BEGIN (or first position) and the last vertex or END
};
std::vector<VertexList> vertex_lists(const std::vector<Entry>& e) {
    std::vector<VertexList> out;
    bool open = false;
    for (size_t i = 0; i < e.size(); i += std::max<size_t>(1, entry_count(e[i].op))) {
        const uint8_t op = e[i].op;
        if (op == 0x40) {
            out.push_back({i, i});
            open = true;
        } else if (op == 0x41) {
            if (open) out.back().last = i;
            open = false;
        } else if (is_position_op(op)) {
            if (!open) out.push_back({i, i}), open = true;
            out.back().last = i + std::min<size_t>(entry_count(op), e.size() - i) - 1;
        }
    }
    return out;
}

// A POP's 6-bit signed count.
inline int pop_count(uint32_t param) { return int32_t(param << 26) >> 26; }

// Commands that change no matrix, the stack or lights (between a POP and its PUSH, a chunk may set its attributes).
inline bool is_state_op(uint8_t op) {
    return op == 0x00 || op == 0x20 || op == 0x22 || (op >= 0x29 && op <= 0x2B) || op == 0x30 || op == 0x31;
}

// Before each entry (and after the last), the PUSH that put on the position stack the matrix a POP 1 there would take
// back: SIZE_MAX where that is not known (pushed before the stream, or a STORE since, which may have written over it).
// A PUSH of the matrix a POP 1 just took back (a row of trees each drawn from the camera) keeps the PUSH it came from.
std::vector<size_t> stack_tops(const std::vector<Entry>& e) {
    std::vector<size_t> top(e.size() + 1, SIZE_MAX), level;  // (pushes by level, counted from where the stream began)
    int64_t sp = 0;
    uint8_t mode = 0;
    bool popped = false;  // (the matrix is the one a POP 1 took back)
    const auto below_top = [&] { return sp > 0 && size_t(sp) <= level.size() ? level[size_t(sp) - 1] : SIZE_MAX; };
    for (size_t i = 0; i < e.size();) {
        const size_t n = std::min<size_t>(std::max<size_t>(1, entry_count(e[i].op)), e.size() - i);
        const size_t t = below_top();
        for (size_t k = 0; k < n; k++) top[i + k] = t;
        const uint8_t op = e[i].op;
        if (op == 0x10) {
            mode = uint8_t(e[i].param & 3);
        } else if (mode == 1 || mode == 2) {
            if (op == 0x11) {
                if (sp >= 0) {
                    if (level.size() <= size_t(sp)) level.resize(size_t(sp) + 1, SIZE_MAX);
                    if (!popped) level[size_t(sp)] = i;
                }
                ++sp;
            } else if (op == 0x12) {
                sp -= pop_count(e[i].param);
            } else if (op == 0x13) {
                std::fill(level.begin(), level.end(), SIZE_MAX);
            }
        }
        if (op == 0x12) popped = (mode == 1 || mode == 2) && pop_count(e[i].param) == 1;
        else if (!is_state_op(op)) popped = false;
        i += n;
    }
    top[e.size()] = below_top();
    return top;
}

// The state a chunk inherits for its vertices from the stream before it, as commands to send first: the material, the
// polygon and texture attributes, and the vertex colour and texture coordinates when its first vertex comes before its
// own. false when that state cannot be given by a command (a colour from lighting a normal: it depends on the matrices).
bool inherited_state(const std::vector<Entry>& e, size_t chunk_first, size_t chunk_end, std::vector<Entry>& out) {
    for (uint8_t op : {uint8_t(0x30), uint8_t(0x31), uint8_t(0x29), uint8_t(0x2A), uint8_t(0x2B)})
        if (const size_t i = last_before(e, chunk_first, op); i != SIZE_MAX) out.push_back(e[i]);
    // (DIF_AMB with bit 15 set gives the vertex colour its diffuse colour too)
    const auto sets_colour = [&](size_t i) { return e[i].op == 0x20 || (e[i].op == 0x30 && (e[i].param & 0x8000)); };
    bool colour = false, texcoord = false;
    for (size_t i = chunk_first; i < chunk_end && i < e.size(); i += std::max<size_t>(1, entry_count(e[i].op))) {
        const uint8_t op = e[i].op;
        colour |= sets_colour(i) || op == 0x21;
        texcoord |= op == 0x22;
        if (!is_position_op(op)) continue;
        if (!colour) {
            size_t c = SIZE_MAX;
            for (size_t k = std::min(chunk_first, e.size()); k-- > 0;)
                if (sets_colour(k) || e[k].op == 0x21) {
                    c = k;
                    break;
                }
            if (c != SIZE_MAX && e[c].op == 0x21) return false;
            if (c != SIZE_MAX) out.push_back(Entry{0x20, e[c].param & 0x7FFF});
        }
        if (!texcoord)
            if (const size_t t = last_before(e, chunk_first, 0x22); t != SIZE_MAX) out.push_back(e[t]);
        break;
    }
    return true;
}

// Chunks left over by align() that are the same thing standing (nearly) still in both scenes, drawn at another point of
// the stream (the game sorts what it draws): blended where they are in `b`. Only chunks that hold their vertex lists
// whole; nearest first. Then those that differ in their texture or palette alone (the next picture of a flame).
std::vector<std::pair<size_t, size_t>> reordered(const std::vector<Entry>& a, const std::vector<Entry>& b,
                                                 const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                 const std::vector<std::pair<size_t, size_t>>& pairs) {
    std::vector<std::pair<size_t, size_t>> out;
    if (pairs.size() == ca.size() || pairs.size() == cb.size()) return out;
    std::vector<bool> ua(ca.size(), false), ub(cb.size(), false);
    for (const auto& [i, j] : pairs) ua[i] = ub[j] = true;
    std::unordered_multimap<uint64_t, size_t> left;
    for (size_t i = 0; i < ca.size(); i++)
        if (!ua[i] && ca[i].placed) left.insert({ca[i].shape, i});
    if (left.empty()) return out;
    constexpr double kStill = 0.5;  // units
    std::vector<std::tuple<bool, double, size_t, size_t>> near;  // (first: drawn with another texture)
    for (size_t j = 0; j < cb.size(); j++) {
        if (ub[j] || !cb[j].placed) continue;
        const auto [lo, hi] = left.equal_range(cb[j].shape);
        for (auto it = lo; it != hi; ++it)
            if (ca[it->second].head == cb[j].head && ca[it->second].model == cb[j].model)
                if (const double d = world_distance(ca[it->second], cb[j]); d < kStill)
                    near.push_back({ca[it->second].key != cb[j].key, d, it->second, j});
    }
    if (near.empty()) return out;
    const auto split = [](const std::vector<Entry>& e, const std::vector<Chunk>& c) {
        const std::vector<size_t> in = chunk_of(e, c);
        std::vector<bool> s(c.size(), false);
        for (const VertexList& l : vertex_lists(e))
            if (in[l.first] != in[l.last] || e[l.first].op != 0x40)
                for (size_t k = in[l.first]; k <= in[l.last] && k < s.size(); k++) s[k] = true;
        return s;
    };
    const std::vector<bool> sa = split(a, ca), sb = split(b, cb);
    std::sort(near.begin(), near.end());
    for (const auto& [other, d, i, j] : near)
        if (!ua[i] && !ub[j] && !sa[i] && !sb[j]) out.push_back({i, j}), ua[i] = ub[j] = true;
    return out;
}

// Takes out the pairs (of align() and reordered()) that may be two things: ones that moved by more than half the way to
// another of the same shape, while nothing next to them moved so and hardly any of those others went along. In a
// cloud of smoke the nearest puff may be the next one, its own being gone; the parts of a body, the links of a chain and
// the wheels of a train move together. What is taken out is drawn where the game has it: at 30 fps, but never in a
// wrong place.
void drop_unsure(const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                 std::vector<std::pair<size_t, size_t>>& pairs, std::vector<std::pair<size_t, size_t>>& moved) {
    const auto steps = [&](size_t i, size_t j) {
        const Chunk &x = ca[i], &y = cb[j];
        if (!x.placed || !y.placed || world_distance(x, y) <= kStandsStill) return false;
        // (the same matrix in both: it stays on screen as the camera moves)
        return x.tx != y.tx || x.ty != y.ty || x.tz != y.tz || x.linear != y.linear;
    };
    // The pairs that moved, and what stands where by shape.
    std::vector<std::pair<size_t, size_t>> movers;
    for (const auto* v : {&pairs, &moved})
        for (const auto& [i, j] : *v)
            if (steps(i, j)) movers.push_back({i, j});
    if (movers.empty()) return;
    std::unordered_map<uint64_t, std::vector<size_t>> like_a, like_b, look_a, look_b;
    for (size_t i = 0; i < ca.size(); i++)
        if (ca[i].placed) like_a[ca[i].shape].push_back(i), look_a[ca[i].look].push_back(i);
    for (size_t j = 0; j < cb.size(); j++)
        if (cb[j].placed) like_b[cb[j].shape].push_back(j), look_b[cb[j].look].push_back(j);
    std::vector<size_t> to(ca.size(), SIZE_MAX), from(cb.size(), SIZE_MAX);
    for (const auto* v : {&pairs, &moved})
        for (const auto& [i, j] : *v) to[i] = j, from[j] = i;
    const auto unsure = [&](size_t pi, size_t pj) {
        const Chunk &x = ca[pi], &y = cb[pj];
        const double d = world_distance(x, y);
        // How far the step of the pair (i, j) is from this one's, as a share of it.
        const auto off = [&](size_t i, size_t j) {
            if (i == SIZE_MAX || j == SIZE_MAX || !ca[i].placed || !cb[j].placed) return 1e9;
            double o = 0;
            for (size_t k = 0; k < 3; k++)
                o = std::max(o, std::abs(double(cb[j].world[k]) - ca[i].world[k] - (double(y.world[k]) - x.world[k])));
            return o / d;
        };
        int with = 0, others = 0;
        for (const size_t i : like_a[x.shape])
            if (i != pi && world_distance(ca[i], x) < 2 * d) ++(off(i, to[i]) < 0.35 ? with : others);
        for (const size_t j : like_b[y.shape])
            if (j != pj && world_distance(cb[j], y) < 2 * d) ++(off(from[j], j) < 0.35 ? with : others);
        // (the same picture after other commands: the first of the shadows loads the camera, the others only pop it, so
        // when the first is gone the next one stands in its place)
        for (const size_t i : look_a[x.look])
            if (ca[i].shape != x.shape && world_distance(ca[i], x) < 2 * d) ++(off(i, to[i]) < 0.35 ? with : others);
        for (const size_t j : look_b[y.look])
            if (cb[j].shape != y.shape && world_distance(cb[j], y) < 2 * d) ++(off(from[j], j) < 0.35 ? with : others);
        if (others <= 3 * with) return false;
        return std::none_of(movers.begin(), movers.end(), [&](const auto& m) {
            return m.first != pi && world_distance(ca[m.first], x) < 2 * d &&
                   off(m.first, m.second) < (ca[m.first].shape == x.shape ? 0.1 : 0.3);
        });
    };
    std::vector<bool> out(ca.size(), false);  // (all judged before any is taken out)
    for (const auto& [i, j] : movers) out[i] = unsure(i, j);
    for (auto* v : {&pairs, &moved}) std::erase_if(*v, [&](const auto& p) { return out[p.first]; });
}

// Two chunks as runs of commands that are the same (by opcode), and steps: commands multiplying the matrix that are
// written another way in each. The game writes a bone as one 4x3 matrix, or as a translation, a scale and a rotation
// in the frames of an animation where the bone is stretched a little.
struct Runs {
    std::vector<std::array<size_t, 3>> same;   // where in a, where in b, how many entries
    std::vector<std::array<size_t, 4>> steps;  // where in a, how many entries, where in b, how many
};
bool runs_of(const std::vector<Entry>& a, const Chunk& x, const std::vector<Entry>& b, const Chunk& y, Runs& out) {
    const size_t ea = x.first + x.entries, eb = y.first + y.entries;
    if (ea > a.size() || eb > b.size()) return false;
    const auto step_end = [](const std::vector<Entry>& e, size_t i, size_t end) {
        while (i < end && e[i].op >= 0x19 && e[i].op <= 0x1C) i += size_t(entry_count(e[i].op));
        return i;
    };
    // (a scale does not act on normals, as the 3x3 part of a matrix does: only ones that hardly matter)
    const auto small_scales = [](const std::vector<Entry>& e, size_t i, size_t end) {
        for (; i < end; i += size_t(entry_count(e[i].op)))
            if (e[i].op == 0x1B)
                for (size_t k = 0; k < 3; k++)
                    if (std::abs(int64_t(int32_t(e[i + k].param)) - 4096) > kJumpLinear) return false;
        return true;
    };
    size_t i = x.first, j = y.first;
    while (i < ea || j < eb) {
        const size_t i1 = step_end(a, i, ea), j1 = step_end(b, j, eb);
        if (i1 > ea || j1 > eb) return false;
        if (i1 == i && j1 == j) {
            if (i >= ea || j >= eb || a[i].op != b[j].op) return false;
            const size_t n = size_t(entry_count(a[i].op));
            if (i + n > ea || j + n > eb) return false;
            out.same.push_back({i, j, n});
            i += n, j += n;
            continue;
        }
        if (i1 - i == j1 - j && std::equal(a.begin() + ptrdiff_t(i), a.begin() + ptrdiff_t(i1), b.begin() + ptrdiff_t(j),
                                           [](const Entry& p, const Entry& q) { return p.op == q.op; })) {
            out.same.push_back({i, j, i1 - i});
        } else {
            // (blended, it is written as one 4x3 matrix in b's place)
            if (j1 - j < size_t(entry_count(0x19)) || !small_scales(a, i, i1) || !small_scales(b, j, j1)) return false;
            out.steps.push_back({i, i1 - i, j, j1 - j});
        }
        i = i1, j = j1;
    }
    return true;
}

// What the commands of a step (4x3 and 3x3 matrices, scales, translations) multiply the matrix by, as one 4x3 command.
std::vector<Entry> step_matrix(const std::vector<Entry>& e, size_t i, size_t n) {
    Affine m;
    for (size_t k = 0; k < 3; k++) m.r[k][k] = 1;
    const auto fx = [&](size_t k) { return int32_t(e[k].param) / 4096.0; };
    for (const size_t end = i + n; i < end; i += size_t(entry_count(e[i].op))) {
        Affine c;
        for (size_t k = 0; k < 3; k++) c.r[k][k] = 1;
        const uint8_t op = e[i].op;
        if (op == 0x19 || op == 0x1A)
            for (size_t r = 0; r < 3; r++)
                for (size_t k = 0; k < 3; k++) c.r[r][k] = fx(i + r * 3 + k);
        if (op == 0x1B)
            for (size_t k = 0; k < 3; k++) c.r[k][k] = fx(i + k);
        if (op == 0x19 || op == 0x1C)
            for (size_t k = 0; k < 3; k++) c.t[k] = fx(i + (op == 0x19 ? 9 : 0) + k);
        const std::array<double, 3> t = vec_mul(c.t, m.r);
        for (size_t k = 0; k < 3; k++) m.t[k] += t[k];
        m.r = mul(c.r, m.r);
    }
    std::vector<Entry> out(12, Entry{0x19, 0});
    const auto put = [&](size_t k, double v) {
        out[k].param = uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0)));
    };
    for (size_t r = 0; r < 3; r++)
        for (size_t k = 0; k < 3; k++) put(r * 3 + k, m.r[r][k]);
    for (size_t k = 0; k < 3; k++) put(9 + k, m.t[k]);
    return out;
}

// Adds to the pairs of align() the chunks between two of them that draw the same thing in the same place and differ
// only in how they write their matrices (runs_of). The commands after a chunk's last vertex are the next thing's:
// Link's whole skeleton came with the last piece of the ground, and in a scene where one more of his bones was
// stretched, none of him was blended.
void pair_rewritten(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Chunk>& ca,
                    const std::vector<Chunk>& cb, std::vector<std::pair<size_t, size_t>>& pairs) {
    // (the polygon attributes, the texture and its palette each list is drawn with, as in the chunks' keys)
    const auto drawn_alike = [&](const Chunk& x, const Chunk& y) {
        const auto look = [](const std::vector<Entry>& e, const Chunk& c) {
            std::vector<uint32_t> v;
            for (size_t i = c.first; i < c.first + c.head; i += size_t(entry_count(e[i].op)))
                if (e[i].op == 0x40)
                    for (const uint8_t op : {uint8_t(0x29), uint8_t(0x2A), uint8_t(0x2B)}) {
                        const size_t at = last_before(e, i, op);
                        v.push_back(at == SIZE_MAX ? 0 : op == 0x29 ? e[at].param & 0xFF3F : e[at].param);
                    }
            return v;
        };
        return look(a, x) == look(b, y);
    };
    std::vector<std::pair<size_t, size_t>> out;
    size_t i = 0, j = 0;
    for (size_t k = 0; k <= pairs.size(); k++) {
        const size_t i1 = k < pairs.size() ? pairs[k].first : ca.size(), j1 = k < pairs.size() ? pairs[k].second : cb.size();
        for (; j < j1; j++) {
            if (!cb[j].head) continue;
            for (size_t c = i; c < i1; c++) {
                if (ca[c].model != cb[j].model || ca[c].head != cb[j].head || ca[c].placed != cb[j].placed ||
                    ca[c].key == cb[j].key || (ca[c].placed && world_distance(ca[c], cb[j]) > kMaxStep))
                    continue;
                Runs r;
                if (!runs_of(a, ca[c], b, cb[j], r) || !drawn_alike(ca[c], cb[j])) continue;
                out.push_back({c, j});
                i = c + 1;
                break;
            }
        }
        if (k < pairs.size()) out.push_back(pairs[k]);
        i = i1 + 1, j = j1 + 1;
    }
    pairs = std::move(out);
}

// What switch_halfway() makes of a pair of scenes, the same for every picture before half way: the newer stream in
// pieces, with the older scene's things between them.
struct Halfway {
    struct Piece {
        size_t first = 0, end = 0;    // of the newer stream
        std::vector<Entry> insert;    // drawn before it
        std::vector<size_t> cameras;  // where `insert` loads the older scene's camera
        std::vector<size_t> alone;    // where it loads a thing's own matrix, seen from that camera
    };
    std::vector<Piece> pieces;
    size_t dropped = 0, restored = 0;
};

// See blend(): before half way, what the newer scene has alone is left out and what the older one had alone is drawn,
// gap by gap between the aligned chunks, where that can be done exactly; a gap where it cannot is left as it is (a
// newer thing whose older one cannot be drawn would vanish for half the time).
void switch_halfway(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Chunk>& ca,
                    const std::vector<Chunk>& cb, const std::vector<std::pair<size_t, size_t>>& pairs,
                    const std::vector<std::pair<size_t, size_t>>& moved, Halfway& result) {
    // (Too little in common is another scene, not motion: as PH-PC-Recomp, at least half of the newer one.)
    size_t matched = 0;
    for (const auto& [i, j] : pairs) matched += cb[j].entries;
    if (pairs.empty() || matched * 2 < b.size()) return;
    std::vector<size_t> pair_of_a(ca.size(), SIZE_MAX);
    std::vector<bool> b_matched(cb.size(), false);
    for (const auto& [i, j] : pairs) pair_of_a[i] = j, b_matched[j] = true;
    // (in both scenes, at another point of the stream: neither left out nor put back)
    std::vector<bool> a_moved(ca.size(), false), b_moved(cb.size(), false);
    for (const auto& [i, j] : moved) a_moved[i] = true, b_moved[j] = true;
    const std::vector<size_t> cia = chunk_of(a, ca), cib = chunk_of(b, cb);
    const std::vector<uint8_t> mode_a = modes_before(a), mode_b = modes_before(b);
    const std::vector<VertexList> la = vertex_lists(a), lb = vertex_lists(b);
    const std::vector<size_t> top_a = stack_tops(a), top_b = stack_tops(b);

    // Chunks of `a` that hold whole vertex lists and nothing that changes state beyond the next chunk (the matrix
    // stack's position, the mode, lights): they can be drawn in another stream. A list that runs on into later chunks
    // (a skinned model, restoring another bone's matrix between its vertices) makes them one unit, drawn together:
    // unit_end[its first chunk] is its last, and the others are in_unit.
    std::vector<bool> a_has_list(ca.size(), false), a_split(ca.size(), false), in_unit(ca.size(), false);
    std::vector<size_t> unit_end(ca.size());
    for (size_t c = 0; c < ca.size(); c++) unit_end[c] = c;
    size_t u0 = SIZE_MAX, u1 = 0;
    const auto close_unit = [&] {
        if (u0 == SIZE_MAX) return;
        unit_end[u0] = u1;
        for (size_t c = u0 + 1; c <= u1; c++) in_unit[c] = true;
        u0 = SIZE_MAX;
    };
    for (const VertexList& l : la) {
        const size_t c0 = cia[l.first], c1 = cia[l.last];
        if (c0 == SIZE_MAX || c1 == SIZE_MAX) continue;
        a_has_list[c0] = true;
        if (a[l.first].op != 0x40) {
            for (size_t c = c0; c <= c1; c++) a_split[c] = true;
            continue;
        }
        if (c0 == c1) continue;
        if (u0 != SIZE_MAX && c0 <= u1) u1 = std::max(u1, c1);
        else close_unit(), u0 = c0, u1 = c1;
    }
    close_unit();
    const auto a_drawable = [&](size_t i0, size_t i1, size_t j1) {
        for (size_t i = i0; i <= i1; i++) {
            if (a_split[i] || ca[i].entries == 0) return false;
            if (i > i0 && ca[i].first != ca[i - 1].first + ca[i - 1].entries) return false;
        }
        const size_t first = ca[i0].first, end = ca[i1].first + ca[i1].entries;
        const uint8_t op0 = a[first].op;
        // (sets the matrix whole, or takes one back from the stack)
        if (op0 != 0x12 && op0 != 0x14 && op0 != 0x15 && op0 != 0x16 && op0 != 0x17) return false;
        const uint8_t m = mode_a[first];
        if ((m != 1 && m != 2) || m != mode_b[cb[j1].first]) return false;
        size_t push = SIZE_MAX;  // (the PUSH after the first POP)
        for (size_t x = first; x < end; x += std::max<size_t>(1, entry_count(a[x].op))) {
            const uint8_t op = a[x].op;
            if (op == 0x12 && x == first) {
                // POP 1 and PUSH (each of a row of trees drawn from the matrix under it; its attributes may be set in
                // between): the stack is left as it was. The matrix taken back is the same one in both streams: pushed at the same place in chunks
                // that align (the camera).
                if (pop_count(a[x].param) != 1) return false;
                push = x + 1;
                while (push < end && is_state_op(a[push].op)) push += std::max<size_t>(1, entry_count(a[push].op));
                if (push >= end || a[push].op != 0x11) return false;
                const size_t pa = top_a[x], pb = top_b[cb[j1].first];
                if (pa == SIZE_MAX || pb == SIZE_MAX || cia[pa] == SIZE_MAX || cib[pb] == SIZE_MAX) return false;
                if (pair_of_a[cia[pa]] != cib[pb] || pa - ca[cia[pa]].first != pb - cb[cib[pb]].first) return false;
                continue;
            }
            if (op == 0x11 && x == push) continue;
            // (the material too: what it was is sent back after, as the attributes; and NOPs)
            const bool ok = op == 0x00 || op == 0x14 || op == 0x15 || (op >= 0x16 && op <= 0x1C) ||
                            (op >= 0x20 && op <= 0x2B) || op == 0x30 || op == 0x31 || op == 0x40 || op == 0x41;
            if (!ok) return false;
            if (op != 0x14) continue;
            // A restored matrix is the same one in both streams: stored by chunks that align (the camera).
            const int slot = int(a[x].param & 0x1F);
            const size_t sa = last_before(a, first, 0x13, slot), sb = last_before(b, cb[j1].first, 0x13, slot);
            if (sa == SIZE_MAX || sb == SIZE_MAX || pair_of_a[cia[sa]] != cib[sb]) return false;
        }
        return true;
    };

    std::vector<bool> drop(b.size(), false);
    std::vector<std::vector<Entry>> insert_before(cb.size());
    size_t dropped = 0, restored = 0;
    for (size_t k = 0; k <= pairs.size(); k++) {
        const size_t ai0 = k ? pairs[k - 1].first + 1 : 0, bj0 = k ? pairs[k - 1].second + 1 : 0;
        const size_t ai1 = k < pairs.size() ? pairs[k].first : ca.size(), bj1 = k < pairs.size() ? pairs[k].second : cb.size();
        // The newer scene's lists in this gap, and whether each lies in it whole.
        bool bad = false;
        std::vector<const VertexList*> gone;
        for (const VertexList& l : lb) {
            const size_t c0 = cib[l.first], c1 = cib[l.last];
            const bool in0 = c0 >= bj0 && c0 < bj1, in1 = c1 >= bj0 && c1 < bj1;
            if (!in0 && !in1) continue;
            if (c0 == c1 && b_moved[c0]) continue;
            bool whole = in0 && in1;
            for (size_t c = c0; whole && c <= c1; c++) whole = !b_matched[c];
            if (whole) gone.push_back(&l);
            else bad = true;  // (shared with an aligned chunk)
        }
        std::vector<std::pair<size_t, size_t>> back;  // the older scene's units to draw (first and last chunk)
        for (size_t i = ai0; i < ai1; i++) {
            if (in_unit[i]) {
                bad |= a_has_list[i];  // (in a unit begun before the gap, in an aligned chunk)
                continue;
            }
            if (!a_has_list[i] || a_moved[i]) continue;
            if (unit_end[i] >= ai1) {
                bad = true;  // (runs on into an aligned chunk)
                break;
            }
            back.push_back({i, unit_end[i]});
            i = unit_end[i];
        }
        if (gone.empty() && back.empty()) continue;
        std::vector<Entry> ins;
        if (!back.empty() && !bad) {
            if (k == pairs.size()) {
                bad = true;  // (nothing aligned after them to put them before)
            } else {
                const size_t j1 = bj1;
                const Chunk& next = cb[j1];
                // The newer chunk they go before sets the matrix whole and starts its own vertex list.
                size_t f = next.first;
                while (f < next.first + next.entries && b[f].op == 0x10) f++;
                const uint8_t fop = f < b.size() ? b[f].op : 0;
                bad = !(fop == 0x12 || fop == 0x14 || fop == 0x15 || fop == 0x16 || fop == 0x17 || fop == 0x50);
                for (const VertexList& l : lb) bad |= l.first < next.first && l.last >= next.first;
                for (const auto& [i0, i1] : back) {
                    if (bad) break;
                    if (!a_drawable(i0, i1, j1)) {
                        bad = true;
                        break;
                    }
                    const size_t first = ca[i0].first, end = ca[i1].first + ca[i1].entries;
                    std::vector<Entry> pre;
                    if (!inherited_state(a, first, end, pre)) {
                        bad = true;
                        break;
                    }
                    ins.insert(ins.end(), pre.begin(), pre.end());
                    ins.insert(ins.end(), a.begin() + ptrdiff_t(first), a.begin() + ptrdiff_t(end));
                }
                // Then the newer stream's own state back, as it was at that point.
                std::vector<Entry> post;
                if (!bad && !inherited_state(b, next.first, next.first + next.entries, post)) bad = true;
                ins.insert(ins.end(), post.begin(), post.end());
            }
        }
        if (bad) continue;
        for (const VertexList* l : gone) {
            for (size_t x = l->first; x <= l->last; x++)
                if (b[x].op == 0x40 || b[x].op == 0x41 || is_position_op(b[x].op)) drop[x] = true;
            ++dropped;
        }
        if (!back.empty()) {
            insert_before[bj1] = std::move(ins);
            restored += back.size();
        }
    }
    if (!dropped && !restored) return;
    for (size_t j = 0; j < cb.size(); j++) {
        if (!insert_before[j].empty()) result.pieces.push_back({cb[j].first, cb[j].first, std::move(insert_before[j]), {}});
        for (size_t x = cb[j].first; x < cb[j].first + cb[j].entries && x < b.size(); x++) {
            if (drop[x]) continue;
            if (result.pieces.empty() || result.pieces.back().end != x) result.pieces.push_back({x, x, {}, {}});
            result.pieces.back().end = x + 1;
        }
    }
    result.dropped = dropped;
    result.restored = restored;
}

}  // namespace

// Everything about a pair of scenes that does not depend on the moment between them: made once, for the four pictures
// or more that show the pair at 120 Hz.
struct Plan {
    bool cut = false;
    size_t cam_a = SIZE_MAX, cam_b = SIZE_MAX;
    size_t cam_n = 0;  // the entries of the camera's load, where both scenes load it alike
    // A command that differs: a matrix, or a texture coordinate that slid (by ds, dt).
    struct Item {
        size_t ja, jb, len;
        bool object;  // (a matrix in a position mode, other than the camera and what turns just as it does)
        int32_t ds = 0, dt = 0;
    };
    std::vector<Item> items;
    // Matrices written another way in each scene (runs_of), each as one 4x3 command; `at` in b, `n` entries there.
    struct Step {
        std::vector<Entry> old, now;
        size_t at, n;
        bool position;
    };
    std::vector<Step> steps;
    std::vector<size_t> cameras;  // where b loads its camera again
    std::vector<size_t> alone;    // where b loads the matrix of a thing without a pair, and the same of a
    std::vector<size_t> alone_a;
    bool halfway_known = false;
    Halfway halfway;
};

namespace {

bool same_load(const std::vector<Entry>& e, size_t i, const std::vector<Entry>& camera, size_t cam, size_t n) {
    return e[i].op == camera[cam].op && i + n <= e.size() &&
           std::equal(camera.begin() + ptrdiff_t(cam), camera.begin() + ptrdiff_t(cam + n), e.begin() + ptrdiff_t(i),
                      [](const Entry& x, const Entry& y) { return x.param == y.param; });
}

// Where the chunks not in `paired` load a matrix of their own in the camera's view: whole, under the projection the
// camera is seen with, and not one the other scene loads just the same (that stays on the screen as the camera moves).
std::vector<size_t> own_loads(const std::vector<Entry>& e, size_t cam, size_t cam_n, const std::vector<Chunk>& c,
                              const std::vector<bool>& paired, const std::vector<Entry>& other) {
    std::vector<size_t> out;
    std::vector<uint32_t> proj, first;
    uint32_t mode = 0;
    size_t k = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        const uint8_t op = e[i].op;
        const size_t n = size_t(entry_count(op));
        if (i + n > e.size()) break;
        while (k + 1 < c.size() && c[k + 1].first <= i) k++;
        if (op == 0x10) mode = e[i].param & 3;
        if (mode == 0 && is_matrix_op(op)) {
            if (op >= 0x15 && op <= 0x17) proj.clear();
            proj.push_back(op);
            for (size_t p = 0; p < n; p++) proj.push_back(e[i + p].param);
        }
        if (i == cam) first = proj;
        if (i <= cam || (mode != 1 && mode != 2) || (op != 0x16 && op != 0x17) || paired[k] || !c[k].placed) continue;
        if (proj == first && !same_load(e, i, e, cam, cam_n)) out.push_back(i);
    }
    if (out.empty()) return out;
    std::vector<size_t> loads;
    for (size_t i = 0; i < other.size(); i += entry_count(other[i].op))
        if (other[i].op == 0x16 || other[i].op == 0x17) loads.push_back(i);
    std::erase_if(out, [&](size_t i) {
        return std::any_of(loads.begin(), loads.end(),
                           [&](size_t j) { return same_load(other, j, e, i, size_t(entry_count(e[i].op))); });
    });
    return out;
}

// What takes a matrix seen from one camera to the same place seen from another; false if they are the same.
bool camera_step(const std::vector<Entry>& from, size_t i, const std::vector<Entry>& to, Affine& step) {
    Affine x, y, inv;
    if (std::equal(to.begin(), to.end(), from.begin() + ptrdiff_t(i),
                   [](const Entry& p, const Entry& q) { return p.param == q.param; }))
        return false;
    if (!read_affine(from, i, x) || !read_affine(to, 0, y) || !inverse(x, inv)) return false;
    step.r = mul(inv.r, y.r);
    step.t = vec_mul(inv.t, y.r);
    for (size_t k = 0; k < 3; k++) step.t[k] += y.t[k];
    return true;
}

void apply_step(std::vector<Entry>& e, size_t i, const Affine& step) {
    Affine m;
    if (!read_affine(e, i, m)) return;
    const size_t cols = e[i].op == 0x16 ? 4 : 3;
    const Mat3 r = mul(m.r, step.r);
    std::array<double, 3> t = vec_mul(m.t, step.r);
    const auto fx = [](double v) {
        return uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0)));
    };
    for (size_t k = 0; k < 3; k++) {
        for (size_t j = 0; j < 3; j++) e[i + k * cols + j].param = fx(r[k][j]);
        e[i + 3 * cols + k].param = fx(t[k] + step.t[k]);
    }
}

void make_plan(const std::vector<Entry>& a, const std::vector<Entry>& b, Pairs& c, Plan& plan) {
    // A camera cut: show the new scene as it is.
    const size_t cam_a = plan.cam_a = camera_load(a), cam_b = plan.cam_b = camera_load(b);
    if (cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
        cam_b + entry_count(b[cam_b].op) <= b.size() &&
        cam_a + entry_count(a[cam_a].op) <= a.size() && camera_jumped(a, cam_a, b, cam_b)) {
        plan.cut = true;
        return;
    }
    if (projection_jumped(a, b)) {
        plan.cut = true;
        return;
    }
    // The matrix mode each command of `b` runs in: object matrices are the ones in the position modes.
    std::vector<uint8_t> mode(b.size(), 0);
    // For texture coordinates: the texture (TEXIMAGE_PARAM) each command of `b` is drawn with, and the polygon (vertex
    // list, BEGIN_VTXS .. END_VTXS) it belongs to: texture coordinates set before a BEGIN_VTXS are for its list.
    std::vector<uint32_t> tex(b.size(), 0), list(b.size(), 0);
    size_t lists = 0;
    for (size_t i = 0, m = 0, t = 0; i < b.size(); i += entry_count(b[i].op)) {
        if (b[i].op == 0x10) m = b[i].param & 3;
        if (b[i].op == 0x2A) t = b[i].param;
        if (b[i].op == 0x40) ++lists;
        mode[i] = uint8_t(m);
        tex[i] = uint32_t(t);
        list[i] = uint32_t(lists);
    }
    // Each vertex list's span of its texture (12.4 texels; at least one texel), for telling a slide from a jump.
    struct Span {
        int32_t s0 = INT32_MAX, s1 = INT32_MIN, t0 = INT32_MAX, t1 = INT32_MIN;
    };
    std::vector<Span> spans(lists + 2);
    {
        bool open = false;
        for (size_t i = 0; i < b.size(); i += entry_count(b[i].op)) {
            if (b[i].op == 0x40) open = true;
            if (b[i].op == 0x41) open = false;
            if (b[i].op != 0x22) continue;
            const size_t l = open ? list[i] : list[i] + 1;
            list[i] = uint32_t(l);
            const int32_t s = int16_t(b[i].param & 0xFFFF), t = int16_t(b[i].param >> 16);
            Span& sp = spans[l];
            sp.s0 = std::min(sp.s0, s), sp.s1 = std::max(sp.s1, s);
            sp.t0 = std::min(sp.t0, t), sp.t1 = std::max(sp.t1, t);
        }
    }
    // Texture coordinates that slid between the scenes (scrolling sea, sky and spray) are blended; ones that jumped
    // (an animation swapping pictures in one sheet) are not. A slide is less than half the polygon's own span of the
    // texture, the short way round a repeating texture. From LinkFarore's PH-PC-Recomp (runtime/src/interp3d.c,
    // render_pair; GPL-2.0-or-later).
    const auto slid = [&](size_t ja, size_t jb, int32_t& ds, int32_t& dt) {
        const uint32_t pa = a[ja].param, pb = b[jb].param;
        if (pa == pb) return false;
        const Span& sp = spans[list[jb]];
        const int32_t span_s = sp.s1 >= sp.s0 ? std::max(16, sp.s1 - sp.s0) : 16;
        const int32_t span_t = sp.t1 >= sp.t0 ? std::max(16, sp.t1 - sp.t0) : 16;
        const uint32_t tp = tex[jb];
        ds = int16_t(pb & 0xFFFF) - int16_t(pa & 0xFFFF), dt = int16_t(pb >> 16) - int16_t(pa >> 16);
        const auto short_way = [](int32_t& d, int32_t size) {
            d %= size;
            if (d > size / 2) d -= size;
            if (d < -size / 2) d += size;
        };
        if (tp & (1u << 16)) short_way(ds, 16 * (8 << ((tp >> 20) & 7)));  // (repeating in s: the width in 12.4)
        if (tp & (1u << 17)) short_way(dt, 16 * (8 << ((tp >> 23) & 7)));
        return std::abs(ds) * 2 <= span_s && std::abs(dt) * 2 <= span_t;
    };
    // A matrix turned just as the camera is, in both scenes: the camera loaded again (a game may load it for each piece
    // of the map), or something that stands in the world unturned. Its vertices or its place are then far from the
    // origin the matrix turns about: its rotation on an arc with its translation on a straight line do not fit
    // together, and every blended picture is off to a side while the camera turns (#527). It is blended as the camera.
    constexpr int64_t kSameTurn = 8;  // in 1/4096: the game rounds each load a little differently
    const auto turned_as_camera = [&](size_t ja, size_t jb) {
        if (cam_a == SIZE_MAX || cam_b == SIZE_MAX || b[jb].op != b[cam_b].op || a[cam_a].op != b[cam_b].op) return false;
        int rows[3];
        if (!linear_rows(b[jb].op, rows)) return false;
        const size_t n = size_t(entry_count(b[jb].op));
        if (cam_a + n > a.size() || cam_b + n > b.size()) return false;
        const auto same_turn = [&](const std::vector<Entry>& e, size_t i, size_t cam) {
            for (const int r : rows)
                for (size_t p = size_t(r); p < size_t(r) + 3; p++)
                    if (std::abs(int64_t(int32_t(e[i + p].param)) - int32_t(e[cam + p].param)) > kSameTurn) return false;
            return true;
        };
        return same_turn(a, ja, cam_a) && same_turn(b, jb, cam_b);
    };
    // What differs in a run of commands that is the same in both scenes: matrix commands and texture coordinates.
    const auto add_range = [&](size_t ia, size_t ib, size_t n) {
        for (size_t k = 0; k < n;) {
            const uint8_t op = b[ib + k].op;
            const size_t len = std::min<size_t>(entry_count(op), n - k);
            const size_t ja = ia + k, jb = ib + k;
            k += len;
            if (op == 0x22) {
                int32_t ds = 0, dt = 0;
                if (slid(ja, jb, ds, dt)) plan.items.push_back({ja, jb, 1, false, ds, dt});
                continue;
            }
            if (!is_matrix_param_op(op) || len != size_t(entry_count(op))) continue;
            bool changed = false;
            for (size_t p = 0; p < len; p++) changed |= a[ja + p].param != b[jb + p].param;
            if (!changed) continue;
            const bool object = (mode[jb] == 1 || mode[jb] == 2) && jb != cam_b && !turned_as_camera(ja, jb);
            plan.items.push_back({ja, jb, len, object});
        }
    };
    if (c.a != a.data() || c.na != a.size() || c.b != b.data() || c.nb != b.size()) {
        if (c.b == a.data() && c.nb == a.size()) c.ca = std::move(c.cb);
        else c.ca = chunks(a);
        c.cb = chunks(b);
        c.pairs = align(c.ca, c.cb);
        pair_rewritten(a, b, c.ca, c.cb, c.pairs);
        c.moved = reordered(a, b, c.ca, c.cb, c.pairs);
        drop_unsure(c.ca, c.cb, c.pairs, c.moved);
        c.a = a.data(), c.na = a.size(), c.b = b.data(), c.nb = b.size();
    }
    const std::vector<Chunk>&ca = c.ca, &cb = c.cb;
    // (all of a chunk, or up to its last vertex when something else follows that)
    const auto same = [&](size_t i, size_t j) {
        const auto x = a.begin() + ptrdiff_t(ca[i].first), y = b.begin() + ptrdiff_t(cb[j].first);
        const size_t head = std::min(ca[i].head, cb[j].head);
        const bool whole = ca[i].entries == cb[j].entries &&
                           std::equal(x + ptrdiff_t(head), x + ptrdiff_t(ca[i].entries), y + ptrdiff_t(head),
                                      [](const Entry& p, const Entry& q) { return p.op == q.op; });
        return whole ? cb[j].entries : ca[i].head == cb[j].head ? head : 0;
    };
    for (const auto& [i, j] : c.moved) add_range(ca[i].first, cb[j].first, same(i, j));
    bool cam_blended = false;
    for (const auto& [i, j] : c.pairs) {
        size_t n = same(i, j);
        Runs runs;
        if (ca[i].key != cb[j].key && runs_of(a, ca[i], b, cb[j], runs)) {
            for (const auto& [x, y, count] : runs.same) add_range(x, y, count);
            for (const auto& [x, nx, y, ny] : runs.steps)
                plan.steps.push_back({step_matrix(a, x, nx), step_matrix(b, y, ny), y, ny, mode[y] == 1 || mode[y] == 2});
            n = cb[j].entries;
        } else {
            add_range(ca[i].first, cb[j].first, n);
        }
        if (cam_b != SIZE_MAX && cam_b >= cb[j].first && cam_b < cb[j].first + n) cam_blended = true;
    }
    if (cam_a == SIZE_MAX || cam_b == SIZE_MAX || a[cam_a].op != b[cam_b].op) return;
    const size_t n = size_t(entry_count(b[cam_b].op));
    if (cam_a + n > a.size() || cam_b + n > b.size()) return;
    if (!cam_blended) add_range(cam_a, cam_b, n);
    // The camera is loaded again for each layer (the shadows on the ground, the effects), in one chunk with the layer's
    // first thing. When that thing went out of view the chunk has no pair, and its camera stayed at the newer scene's:
    // every shadow stepped ahead of its tree. Each of those loads is the camera, wherever it is.
    plan.cam_n = n;
    for (size_t i = cam_b + n; i < b.size(); i += entry_count(b[i].op))
        if ((mode[i] == 1 || mode[i] == 2) && same_load(b, i, b, cam_b, n)) plan.cameras.push_back(i);
    // So does a thing without a pair whose own matrix has the camera in it (a flame, in the frame its picture changes):
    // left as it was it stood ahead of the room, or behind it, and its depth among what is around it changed for a moment.
    std::vector<bool> pa(ca.size(), false), pb(cb.size(), false);
    for (const auto* v : {&c.pairs, &c.moved})
        for (const auto& [i, j] : *v) pa[i] = pb[j] = true;
    plan.alone = own_loads(b, cam_b, n, cb, pb, a);
    plan.alone_a = own_loads(a, cam_a, n, ca, pa, b);
}

}  // namespace

Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            Pairs* cached) {
    Pairs local;
    Pairs& c = cached ? *cached : local;
    if (!c.plan || c.a != a.data() || c.na != a.size() || c.b != b.data() || c.nb != b.size()) {
        auto plan = std::make_shared<Plan>();
        make_plan(a, b, c, *plan);
        if (plan->cut) return {0, 0, true};
        c.plan = std::move(plan);
    }
    Plan& plan = *c.plan;
    const auto lerp = [&](uint32_t x, uint32_t y) {
        const int64_t from = int32_t(y), to = int32_t(x);  // from the new scene back towards the old one
        return uint32_t(int32_t(from + (to - from) * (den - num) / den));
    };
    const auto lerp_tex = [&](int32_t from, int32_t d) {  // from the new value back by d (the old one's difference)
        return int32_t(from - int64_t(d) * (den - num) / den);
    };
    size_t blended = 0, snapped = 0;
    for (const Plan::Item& item : plan.items) {
        const size_t ja = item.ja, jb = item.jb;
        const uint8_t op = b[jb].op;
        if (op == 0x22) {
            const uint32_t pb = b[jb].param;
            const int32_t s = lerp_tex(int16_t(pb & 0xFFFF), item.ds), t = lerp_tex(int16_t(pb >> 16), item.dt);
            out[jb].param = (uint32_t(uint16_t(int16_t(t))) << 16) | uint16_t(int16_t(s));
            ++blended;
            continue;
        }
        // Object matrices turn along the shortest arc. The camera stays element-wise: like RT64, which found
        // cameras look better that way, and its jumps are what detects cuts.
        int rows[3];
        Linear linear = Linear::Unsupported;
        if (item.object && linear_rows(op, rows)) {
            if (jumped(a, ja, out, jb, /*outside_3x3=*/true)) {
                ++snapped;
                continue;
            }
            linear = blend_linear(a, ja, out, jb, double(num) / den);
            if (linear == Linear::Jumped) {
                ++snapped;
                continue;
            }
        }
        if (linear == Linear::Unsupported && jumped(a, ja, out, jb)) {
            ++snapped;
            continue;
        }
        for (size_t p = 0; p < item.len; p++) {
            if (a[ja + p].param == b[jb + p].param) continue;
            ++blended;
            const auto in_row = [&](int r) { return p >= size_t(rows[r]) && p < size_t(rows[r]) + 3; };
            const bool in_3x3 = linear == Linear::Blended && (in_row(0) || in_row(1) || in_row(2));
            if (!in_3x3) out[jb + p].param = lerp(a[ja + p].param, b[jb + p].param);
        }
    }
    for (const Plan::Step& step : plan.steps) {
        std::vector<Entry> now = step.now;
        if (!step.position || jumped(step.old, 0, now, 0, /*outside_3x3=*/true) ||
            blend_linear(step.old, 0, now, 0, double(num) / den) != Linear::Blended) {
            ++snapped;
            continue;
        }
        for (size_t p = 9; p < 12; p++) now[p].param = lerp(step.old[p].param, now[p].param);
        for (size_t p = 0; p < step.n; p++) out[step.at + p] = p < now.size() ? now[p] : Entry{0x00, 0};
        ++blended;
    }
    std::vector<Entry> camera;
    if (plan.cam_n) {
        camera.assign(out.begin() + ptrdiff_t(plan.cam_b), out.begin() + ptrdiff_t(plan.cam_b + plan.cam_n));
        for (const size_t i : plan.cameras) std::copy(camera.begin(), camera.end(), out.begin() + ptrdiff_t(i));
        if (Affine step; !plan.alone.empty() && camera_step(b, plan.cam_b, camera, step))
            for (const size_t i : plan.alone) apply_step(out, i, step);
    }
    Blend result{blended, snapped, false};
    if (int64_t(num) * 2 >= den) return result;
    if (!plan.halfway_known) {
        switch_halfway(a, b, c.ca, c.cb, c.pairs, c.moved, plan.halfway);
        plan.halfway_known = true;
        if (plan.cam_n)  // (what is drawn from the older scene stands with the rest: its camera is the blended one too)
            for (Halfway::Piece& piece : plan.halfway.pieces)
                for (size_t i = 0; i < piece.insert.size(); i += entry_count(piece.insert[i].op)) {
                    if (same_load(piece.insert, i, a, plan.cam_a, plan.cam_n)) {
                        piece.cameras.push_back(i);
                    } else if (piece.insert[i].op == 0x16 || piece.insert[i].op == 0x17) {
                        const size_t len = size_t(entry_count(piece.insert[i].op));
                        if (std::any_of(plan.alone_a.begin(), plan.alone_a.end(),
                                        [&](size_t j) { return same_load(piece.insert, i, a, j, len); }))
                            piece.alone.push_back(i);
                    }
                }
    }
    const Halfway& h = plan.halfway;
    if (!h.dropped && !h.restored) return result;
    std::vector<Entry> next;
    next.reserve(out.size() + 1024);
    Affine step;
    const bool stepped = plan.cam_n && camera_step(a, plan.cam_a, camera, step);
    for (const Halfway::Piece& piece : h.pieces) {
        const size_t at = next.size();
        next.insert(next.end(), piece.insert.begin(), piece.insert.end());
        for (const size_t i : piece.cameras) std::copy(camera.begin(), camera.end(), next.begin() + ptrdiff_t(at + i));
        if (stepped)
            for (const size_t i : piece.alone) apply_step(next, at + i, step);
        next.insert(next.end(), out.begin() + ptrdiff_t(piece.first), out.begin() + ptrdiff_t(piece.end));
    }
    out = std::move(next);
    result.dropped = h.dropped;
    result.restored = h.restored;
    return result;
}

// ---------------------------------------------------------------------------------------------------------------
// Which chunks are the same object (chunk_pairs)

std::vector<std::pair<size_t, size_t>> chunk_pairs(const std::vector<Entry>& a, const std::vector<Entry>& b,
                                                   const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                   size_t* found, size_t* placed) {
    std::vector<std::pair<size_t, size_t>> order;
    if (same_opcodes(a, b) && ca.size() == cb.size()) {
        for (size_t i = 0; i < cb.size(); i++) order.push_back({i, i});
    } else {
        order = align(ca, cb);
    }
    struct Id {
        uint64_t model = 0;
        uint64_t look = 0;  // all it draws (vertices, polygon attributes, textures), without its matrices
        bool placed = false;
        std::array<double, 3> at{};
    };
    const auto ids = [](const std::vector<Entry>& e, const std::vector<Chunk>& c) {
        std::vector<Id> out(c.size());
        for (size_t k = 0; k < c.size(); k++) {
            uint64_t h = 1469598103934665603ull, l = h;
            for (size_t i = c[k].first; i < c[k].first + c[k].entries && i < e.size(); i++) {
                const uint8_t op = e[i].op;
                if (is_vertex_op(op)) {
                    h ^= op, h *= 1099511628211ull;
                    h ^= e[i].param, h *= 1099511628211ull;
                }
                if (op >= 0x20 && op != 0x50) {
                    l ^= op, l *= 1099511628211ull;
                    l ^= op == 0x29 ? e[i].param & 0xFF3F : e[i].param, l *= 1099511628211ull;
                }
            }
            out[k].model = h, out[k].look = l;
        }
        const size_t cam = camera_load(e);
        Affine cm, ci;
        if (cam == SIZE_MAX || cam + size_t(entry_count(e[cam].op)) > e.size() || !read_affine(e, cam, cm) ||
            !inverse(cm, ci))
            return out;
        for (const Draw& d : draws(e)) {
            const auto it =
                std::upper_bound(c.begin(), c.end(), d.index, [](size_t i, const Chunk& x) { return i < x.first; });
            if (it == c.begin()) continue;
            Id& id = out[size_t(it - c.begin()) - 1];
            if (id.placed) continue;
            std::array<double, 3> w = vec_mul({d.pos[3][0], d.pos[3][1], d.pos[3][2]}, ci.r);
            for (int k = 0; k < 3; k++) w[size_t(k)] += ci.t[size_t(k)];
            id.at = w, id.placed = true;
        }
        return out;
    };
    const std::vector<Id> ia = ids(a, ca), ib = ids(b, cb);
    // A chunk's size without the flush that ends the last one.
    const auto size_of = [](const std::vector<Entry>& e, const Chunk& c) {
        return c.entries && c.first + c.entries <= e.size() && e[c.first + c.entries - 1].op == 0x50 ? c.entries - 1
                                                                                                     : c.entries;
    };
    constexpr double kSame = 0.5;  // units
    struct Candidate {
        double d;
        size_t i, j;
    };
    std::vector<Candidate> cands;
    std::unordered_multimap<uint64_t, size_t> by_model;
    for (size_t i = 0; i < ca.size(); i++)
        if (ia[i].placed) by_model.insert({ia[i].model ^ ca[i].shape, i});
    for (size_t j = 0; j < cb.size(); j++) {
        if (!ib[j].placed) continue;
        const auto [lo, hi] = by_model.equal_range(ib[j].model ^ cb[j].shape);
        for (auto it = lo; it != hi; ++it) {
            const size_t i = it->second;
            if (ca[i].shape != cb[j].shape || size_of(a, ca[i]) != size_of(b, cb[j]) || ia[i].model != ib[j].model)
                continue;
            double d = 0;
            for (int k = 0; k < 3; k++) d = std::max(d, std::abs(ia[i].at[size_t(k)] - ib[j].at[size_t(k)]));
            if (d < kSame) cands.push_back({d, i, j});
        }
    }
    std::sort(cands.begin(), cands.end(), [](const Candidate& x, const Candidate& y) {
        return x.d != y.d ? x.d < y.d : x.j < y.j;
    });
    std::vector<size_t> pair_of(cb.size(), SIZE_MAX);
    std::vector<bool> used(ca.size(), false);
    size_t by_place = 0;
    for (const Candidate& c : cands)
        if (!used[c.i] && pair_of[c.j] == SIZE_MAX) pair_of[c.j] = c.i, used[c.i] = true, ++by_place;
    if (found) *found = by_place;
    if (placed) {
        *placed = 0;
        for (const Id& id : ib) *placed += id.placed;
    }
    // Pairing by order, unless the two chunks are known to be different objects: drawn the same (`look`: the matrices
    // aside), standing apart, and one of them stands where another chunk drawn the same stood (or stands) in the other
    // scene. A row of statues: only the first loads the camera (11 entries more than the others, which pop it), so
    // when the first goes off screen the next one takes its size and could not be found by place; by order it paired
    // with the one gone, at another place and turned another way.
    std::unordered_multimap<uint64_t, size_t> a_by_look, b_by_look;
    for (size_t i = 0; i < ca.size(); i++)
        if (ia[i].placed) a_by_look.insert({ia[i].look, i});
    for (size_t j = 0; j < cb.size(); j++)
        if (ib[j].placed) b_by_look.insert({ib[j].look, j});
    const auto apart = [](const Id& x, const Id& y) {
        double d = 0;
        for (int k = 0; k < 3; k++) d = std::max(d, std::abs(x.at[size_t(k)] - y.at[size_t(k)]));
        return d >= kSame;
    };
    const auto other_there = [&](const std::unordered_multimap<uint64_t, size_t>& by, const std::vector<Id>& ids,
                                 const Id& here, size_t not_this) {
        const auto [lo, hi] = by.equal_range(here.look);
        for (auto it = lo; it != hi; ++it)
            if (it->second != not_this && !apart(ids[it->second], here)) return true;
        return false;
    };
    const auto different = [&](size_t i, size_t j) {
        if (!ia[i].placed || !ib[j].placed || ia[i].look != ib[j].look || !apart(ia[i], ib[j])) return false;
        return other_there(a_by_look, ia, ib[j], i) || other_there(b_by_look, ib, ia[i], j);
    };
    for (const auto& [i, j] : order)
        if (pair_of[j] == SIZE_MAX && !used[i] && ca[i].entries == cb[j].entries && !different(i, j))
            pair_of[j] = i, used[i] = true;
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t j = 0; j < cb.size(); j++)
        if (pair_of[j] != SIZE_MAX) out.push_back({pair_of[j], j});
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Cameras (transitions between shots)

bool scene_camera(const std::vector<Entry>& e, Camera& c) {
    const size_t i = camera_load(e);
    Affine m;
    if (i == SIZE_MAX || i + size_t(entry_count(e[i].op)) > e.size() || !read_affine(e, i, m)) return false;
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) c.r[r][k] = m.r[size_t(r)][size_t(k)];
        c.t[r] = m.t[size_t(r)];
    }
    return true;
}

bool camera_cut(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    const size_t cam_a = camera_load(a), cam_b = camera_load(b);
    return cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
           cam_b + entry_count(b[cam_b].op) <= b.size() && cam_a + entry_count(a[cam_a].op) <= a.size() &&
           camera_jumped(a, cam_a, b, cam_b);
}

bool lens_cut(const std::vector<Entry>& a, const std::vector<Entry>& b) { return projection_jumped(a, b); }

double lens_height(const std::vector<Entry>& e) {
    const size_t p = projection_load(e);
    if (p == SIZE_MAX || p + size_t(entry_count(e[p].op)) > e.size()) return 0;
    const int32_t yy = int32_t(e[p + (e[p].op == 0x16 ? 5 : 4)].param);
    return yy ? 2 * 4096.0 / std::abs(yy) : 0;
}

double same_place(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    const std::vector<Chunk> ca = chunks(a), cb = chunks(b);
    size_t found = 0, placed = 0;
    chunk_pairs(a, b, ca, cb, &found, &placed);
    return placed ? double(found) / double(placed) : 0.0;
}

Camera camera_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s) {
    const Mat3 ra = to_mat3(a.r), rb = to_mat3(b.r);
    Mat3 ia, ib, qa, qb;
    if (!invert(ra, ia) || !invert(rb, ib) || !rotation_of(ra, qa) || !rotation_of(rb, qb) || det(qa) < 0 || det(qb) < 0)
        return s < 0.5 ? a : b;
    // The points looked at: the eye, plus depth along the view's z axis, back in the world.
    const std::array<double, 3> ea = vec_mul({-a.t[0], -a.t[1], -a.t[2]}, ia),
                                eb = vec_mul({-b.t[0], -b.t[1], -b.t[2]}, ib);
    const std::array<double, 3> da = vec_mul({0, 0, 1}, ia), db = vec_mul({0, 0, 1}, ib);
    std::array<double, 3> w{};
    for (size_t k = 0; k < 3; k++) w[k] = ea[k] + depth_a * da[k] + ((eb[k] + depth_b * db[k]) - (ea[k] + depth_a * da[k])) * s;
    const double depth = depth_a + (depth_b - depth_a) * s;
    Quat pa = to_quat(qa), pb = to_quat(qb);
    double dot = pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3];
    if (dot < 0) {
        for (double& v : pb) v = -v;
        dot = -dot;
    }
    Quat q;
    if (dot > 0.9999) {
        for (size_t i = 0; i < 4; i++) q[i] = pa[i] + (pb[i] - pa[i]) * s;
    } else {
        const double half = std::acos(std::min(1.0, dot)), sn = std::sin(half);
        for (size_t i = 0; i < 4; i++) q[i] = pa[i] * std::sin((1 - s) * half) / sn + pb[i] * std::sin(s * half) / sn;
    }
    const double ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= ql;
    const Mat3 r = from_quat(q);
    const std::array<double, 3> wr = vec_mul(w, r);
    Camera c;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) c.r[i][j] = r[size_t(i)][size_t(j)];
    c.t[0] = -wr[0], c.t[1] = -wr[1], c.t[2] = depth - wr[2];
    return c;
}

bool camera_look_fits(const Camera& a, double depth_a, const Camera& b, double depth_b) {
    std::array<double, 3> ea, ta, eb, tb;
    if (!eye_and_target(a, depth_a, ea, ta) || !eye_and_target(b, depth_b, eb, tb)) return false;
    const double near_d = std::min(std::fabs(depth_a), std::fabs(depth_b));
    if (near_d < 2) return false;
    // The point looked at must stay well ahead of the eye all along (a turn about the same spot brings it through it).
    for (int i = 0; i <= 32; i++) {
        const double s = i / 32.0;
        std::array<double, 3> d;
        for (size_t k = 0; k < 3; k++) d[k] = (tb[k] - eb[k]) * s + (ta[k] - ea[k]) * (1 - s);
        if (length(d) < 0.5 * near_d) return false;
    }
    return true;
}

Camera camera_look_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s) {
    std::array<double, 3> ea, ta, eb, tb;
    const Mat3 ra = to_mat3(a.r), rb = to_mat3(b.r);
    Mat3 qa, qb;
    if (!eye_and_target(a, depth_a, ea, ta) || !eye_and_target(b, depth_b, eb, tb) || !rotation_of(ra, qa) ||
        !rotation_of(rb, qb) || det(qa) < 0 || det(qb) < 0)
        return camera_between(a, depth_a, b, depth_b, s);
    std::array<double, 3> eye, target;
    for (size_t k = 0; k < 3; k++) eye[k] = ea[k] + (eb[k] - ea[k]) * s, target[k] = ta[k] + (tb[k] - ta[k]) * s;
    // The up of the rotation along the shortest arc, square to the new line of sight.
    Quat pa = to_quat(qa), pb = to_quat(qb);
    double dot = pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3];
    if (dot < 0) {
        for (double& v : pb) v = -v;
        dot = -dot;
    }
    Quat q;
    if (dot > 0.9999) {
        for (size_t i = 0; i < 4; i++) q[i] = pa[i] + (pb[i] - pa[i]) * s;
    } else {
        const double half = std::acos(std::min(1.0, dot)), sn = std::sin(half);
        for (size_t i = 0; i < 4; i++) q[i] = pa[i] * std::sin((1 - s) * half) / sn + pb[i] * std::sin(s * half) / sn;
    }
    const double ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= ql;
    const Mat3 qs = from_quat(q);
    // Columns of the rotation: the camera's x, y and z axes in the world (p r: the view's z is p . column 2).
    // (+z: towards the point looked at when its depth is positive, away from it when negative, as the DS's -z ahead)
    std::array<double, 3> z{target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    const double zl = length(z);
    if (zl < 1e-6) return camera_between(a, depth_a, b, depth_b, s);
    const double side = depth_a + (depth_b - depth_a) * s >= 0 ? 1.0 : -1.0;
    for (double& v : z) v *= side / zl;
    std::array<double, 3> y{qs[0][1], qs[1][1], qs[2][1]};
    const double yz = y[0] * z[0] + y[1] * z[1] + y[2] * z[2];
    for (size_t k = 0; k < 3; k++) y[k] -= yz * z[k];
    const double yl = length(y);
    if (yl < 1e-6) return camera_between(a, depth_a, b, depth_b, s);
    for (double& v : y) v /= yl;
    const std::array<double, 3> x{y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
    const Mat3 r{{{x[0], y[0], z[0]}, {x[1], y[1], z[1]}, {x[2], y[2], z[2]}}};
    const std::array<double, 3> er = vec_mul(eye, r);
    Camera c;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) c.r[i][j] = r[size_t(i)][size_t(j)];
        c.t[i] = -er[size_t(i)];
    }
    return c;
}

bool camera_change(const Camera& a, const Camera& b, double& turn, double& moved) {
    const Mat3 ra = to_mat3(a.r), rb = to_mat3(b.r);
    Mat3 ia, ib, qa, qb;
    if (!invert(ra, ia) || !invert(rb, ib) || !rotation_of(ra, qa) || !rotation_of(rb, qb)) return false;
    const Quat pa = to_quat(qa), pb = to_quat(qb);
    const double dot = std::fabs(pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3]);
    turn = 2 * std::acos(std::min(1.0, dot)) * 180 / 3.14159265358979323846;
    const std::array<double, 3> ea = vec_mul({-a.t[0], -a.t[1], -a.t[2]}, ia),
                                eb = vec_mul({-b.t[0], -b.t[1], -b.t[2]}, ib);
    moved = std::sqrt((ea[0] - eb[0]) * (ea[0] - eb[0]) + (ea[1] - eb[1]) * (ea[1] - eb[1]) +
                      (ea[2] - eb[2]) * (ea[2] - eb[2]));
    return true;
}

bool CameraSteps::jumped(const Camera& now, uint64_t vblank, bool cut, bool by_hand) {
    constexpr double kStill = 0.5, kStillTurn = 2.0;  // a frame: a camera that stood may start this quickly
    constexpr double kOnSpot = 0.1, kSpotTurn = 5.0;  // ...one that turns on the spot quicker (fishing, when the fish pulls: 3.2)
    constexpr double kFaster = 2.5;                   // ...and one that moves go this much faster
    constexpr uint64_t kGap = 4;                      // (further apart nothing is blended)
    const Camera before = std::exchange(last_, now);
    const uint64_t gap = vblank - std::exchange(at_, vblank);
    const bool had = std::exchange(have_, true), known = std::exchange(known_, false);
    double turn = 0, moved = 0;
    if (!had || cut || gap == 0 || gap > kGap || !camera_change(before, now, turn, moved)) return false;
    moved /= double(gap), turn /= double(gap);
    if (known && !by_hand && (moved > kStill + kFaster * moved_ || turn > (moved < kOnSpot ? kSpotTurn : kStillTurn) + kFaster * turn_))
        return true;
    known_ = true, moved_ = moved, turn_ = turn;
    return false;
}

void view_from(const Camera& game, const Camera& want, double rot[3][3], double move[3]) {
    Mat3 gi;
    if (!invert(to_mat3(game.r), gi)) {
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) rot[i][j] = i == j;
            move[i] = 0;
        }
        return;
    }
    const Mat3 r = mul(gi, to_mat3(want.r));
    const std::array<double, 3> gr = vec_mul({game.t[0], game.t[1], game.t[2]}, r);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) rot[i][j] = r[size_t(i)][size_t(j)];
        move[i] = want.t[i] - gr[size_t(i)];
    }
}

void apply_view(std::vector<Entry>& e, const double rot[3][3], const double move[3]) {
    const auto fx = [](double v) {
        return uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0)));
    };
    uint32_t mode = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        const uint8_t op = e[i].op;
        if (op == 0x10) mode = e[i].param & 3;
        if ((op != 0x16 && op != 0x17) || (mode != 1 && mode != 2) || i + size_t(entry_count(op)) > e.size()) continue;
        const int cols = op == 0x16 ? 4 : 3;
        double m[4][4] = {};
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < cols; c++) m[r][c] = int32_t(e[i + size_t(r * cols + c)].param) / 4096.0;
        if (cols == 3) m[3][3] = 1;
        double out[4][3];
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) {
                out[r][c] = m[r][3] * move[c];
                for (int k = 0; k < 3; k++) out[r][c] += m[r][k] * rot[k][c];
            }
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) e[i + size_t(r * cols + c)].param = fx(out[r][c]);
    }
}

double middle_depth_of(const std::vector<Entry>& e) { return middle_depth(e); }

// ---------------------------------------------------------------------------------------------------------------
// Pacer (from PH-PC-Recomp's interp3d.c, as written there but for a clock that is not global)

void Pacer::reset() { *this = Pacer{}; }

void Pacer::arrived(uint64_t serial, uint64_t frame) {
    const int last = (hi_ + kHist - 1) % kHist;
    // (a gap in the scenes, or in the frames they came at: start again)
    if (hn_ && (double(serial) != hs_[last] + 1 || double(frame) <= hf_[last] || double(frame) - hf_[last] > 4)) hn_ = 0;
    if (!hn_) hi_ = 0, dly_ = 0;  // (the delay grows again from none: no step back when the scenes start again)
    hs_[hi_] = double(serial);
    hf_[hi_] = double(frame);
    hi_ = (hi_ + 1) % kHist;
    if (hn_ < kHist) hn_++;
}

// The even clock: scene number at frame x is a + rate * x. false when there is too little to go on.
bool Pacer::fit(double& a, double& rate, double& need) const {
    if (hn_ < 4) return false;
    double ms = 0, mf = 0;
    for (int i = 0; i < hn_; i++) ms += hs_[i], mf += hf_[i];
    ms /= hn_, mf /= hn_;
    double sff = 0, sfs = 0;
    for (int i = 0; i < hn_; i++) sff += (hf_[i] - mf) * (hf_[i] - mf), sfs += (hf_[i] - mf) * (hs_[i] - ms);
    if (sff <= 0) return false;
    rate = sfs / sff;
    if (rate < 0.2 || rate > 1.05) return false;  // (not a steady stream of scenes)
    a = ms - rate * mf;
    // The delay needed: just before scene s arrives the clock must not have passed s - 1.
    double late = 0;
    for (int i = 0; i < hn_; i++) late = std::max(late, a + rate * hf_[i] - hs_[i]);
    need = 1.0 + late + 0.15;
    return true;
}

double Pacer::shown(double x, uint64_t latest) {
    double a = 0, rate = 0, need = 0;
    if (!fit(a, rate, need)) return double(latest);
    // The delay follows what is needed a little at a time (a step in it would be a step in the motion), at most at
    // half the scenes' own pace: a moment of slow motion.
    const double dx = x - last_x_;
    last_x_ = x;
    const bool step_ok = dx > 0 && dx < 4;
    const double up = step_ok ? 0.5 * rate * dx : 0.002;
    if (need > dly_) dly_ += std::min(need - dly_, up);
    else dly_ += (need - dly_) * 0.002;
    dly_ = std::min(dly_, 2.5);
    // The fitted line, smoothed: each scene arriving moves it a little; followed at once, the pictures in between
    // stepped short once per arrival.
    const double f = a + rate * x, step = step_ok ? rate * dx : 0;
    if (cs_ < 0 || std::fabs(f - (cs_ + step)) > 0.5) cs_ = f;
    else cs_ += step + (f - (cs_ + step)) * 0.05;
    return cs_ - dly_;
}

}  // namespace ntr::gx
