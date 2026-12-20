#include "gx_match.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <string>

namespace ntr::gx {

std::vector<Chunk> chunks(const std::vector<Entry>& e) {
    std::vector<Chunk> out;
    uint8_t prev_op = 0;
    uint32_t mode = 0;
    uint64_t h = 0, g = 0;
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
        const bool starts = op == 0x10 || op == 0x12 || op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17;
        if (out.empty() || op == 0x50 ||
            (starts && (!is_matrix_op(prev_op) || prev_op == 0x13 || prev_op == 0x11 || prev_op == 0x15))) {
            if (!out.empty()) store_pose(out.back());
            out.push_back({0, 0, i, 0});
            h = g = 1469598103934665603ull;
            pose = Pose{};
        }
        const auto mix = [](uint64_t& x, uint64_t v) {
            x ^= v;
            x *= 1099511628211ull;
        };
        mix(h, op);
        mix(g, op);
        if (op == 0x10) {
            mode = e[i].param & 3;
            mix(h, e[i].param), mix(g, e[i].param);
        } else if (op == 0x2A || op == 0x2B) {
            mix(h, e[i].param);
        } else if (op == 0x29) {  // without the alpha and polygon ID
            mix(h, e[i].param & 0xFFFF), mix(g, e[i].param & 0xFFFF);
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
    return out;
}

std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<std::pair<size_t, size_t>> out;
    if (n == 0 || m == 0) return out;
    std::unordered_map<uint64_t, uint32_t> cnt_a, cnt_b;
    cnt_a.reserve(n);
    cnt_b.reserve(m);
    for (const Chunk& c : a) cnt_a[c.key]++;
    for (const Chunk& c : b) cnt_b[c.key]++;

    // Distance between two chunks in translation units (1.19.12), scaling linear delta so 0x800 == 0x10000.
    const auto chunk_dist = [&](const Chunk& x, const Chunk& y) -> int64_t {
        int64_t d = std::max({std::abs(x.tx - y.tx), std::abs(x.ty - y.ty), std::abs(x.tz - y.tz)});
        for (int k = 0; k < 9; k++)
            d = std::max<int64_t>(d, std::abs(int64_t(x.linear[k]) - y.linear[k]) * 32);
        return d;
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
        if (a[i].key != b[j].key) return 0;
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
            exact = a[k].entries == b[k].entries && match_weight(k, k) > 0;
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
std::vector<std::pair<size_t, size_t>> matched_chunks(const std::vector<Chunk>& a, const std::vector<Chunk>& b) {
    std::vector<std::pair<size_t, size_t>> out;
    // Between aligned chunks a[i0..i1) and b[j0..j1): each of b's matched to the next of a's with its shape and size.
    const auto gap = [&](size_t i0, size_t i1, size_t j0, size_t j1) {
        size_t i = i0;
        for (size_t j = j0; j < j1 && i < i1; j++)
            for (size_t k = i; k < i1; k++)
                if (a[k].shape == b[j].shape && a[k].entries == b[j].entries) {
                    out.push_back({k, j});
                    i = k + 1;
                    break;
                }
    };
    size_t pi = 0, pj = 0;
    for (const auto& [i, j] : align(a, b)) {
        gap(pi, i, pj, j);
        if (a[i].entries == b[j].entries) out.push_back({i, j});
        pi = i + 1, pj = j + 1;
    }
    gap(pi, a.size(), pj, b.size());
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
// An object (not the camera) that moves further than this in one scene jumped: the game moved it, or gave its slot
// to another object. Walking, Link moves some 0.4 units a scene; at 16 units, an object that jumped across the screen
// (an NPC catching up with Link, its shadow) was drawn halfway, where it never was.
constexpr int32_t kJumpObject = 0x4000;  // 4 units

// Whether the matrix command starting at a[ia] / b[ib] jumped. With `outside_3x3`, only the parameters outside its
// 3x3 part are checked (the translation, and the w column of a 4x4), for when that part is blended as a rotation.
bool jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib, bool outside_3x3 = false,
            int32_t translation_limit = kJumpTranslation) {
    const uint8_t op = b[ib].op;
    const int n = entry_count(op);
    for (int k = 0; k < n; k++) {
        const bool in_3x3 = (op == 0x16 || op == 0x18) ? k < 12 && k % 4 != 3 : (op >= 0x17 && op <= 0x1A) && k < 9;
        if (outside_3x3 && in_3x3) continue;
        const int64_t d = int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param);
        // The translation row: the last three parameters of 4x4 (before w) and 4x3 loads/multiplies, and translate.
        const bool translation = op == 0x1C || ((op == 0x17 || op == 0x19) && k >= 9) ||
                                 ((op == 0x16 || op == 0x18) && k >= 12 && k < 15);
        if (std::abs(d) > (translation ? translation_limit : kJumpLinear)) return true;
    }
    return false;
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

// The camera: the matrix loaded in position mode right after the projection (NitroSDK's way: the projection, then
// the camera, only mode switches, stores and lights between), else the first matrix load in position mode (a change
// of the projection is checked on its own: projection_jumped). Spirit Tracks' cutscene of Byrne's fight draws a first
// pass with an identity view before the projection and the camera: taken as the camera, that identity left the real
// camera blended as an object, its translation in a straight line in the view while it turned round the two fighters,
// and the 60 fps frames left the camera's path between the game's own frames: the picture shook.
size_t camera_load(const std::vector<Entry>& e) {
    const size_t p = projection_load(e);
    if (p != SIZE_MAX) {
        uint32_t mode = 0;
        for (size_t i = p + entry_count(e[p].op); i < e.size(); i += entry_count(e[i].op)) {
            const uint8_t op = e[i].op;
            if (op == 0x10) { mode = e[i].param & 3; continue; }
            if ((op == 0x16 || op == 0x17) && (mode == 1 || mode == 2)) return i;
            if (op == 0x11 || op == 0x13 || op == 0x29 || op == 0x2A || op == 0x2B || (op >= 0x30 && op <= 0x34)) continue;
            break;
        }
    }
    uint32_t mode = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) mode = e[i].param & 3;
        if ((e[i].op == 0x16 || e[i].op == 0x17) && (mode == 1 || mode == 2)) return i;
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

// The camera, blended as the motion it is: its 3x3 part along the shortest arc (blend_linear; element-wise when that
// does not decompose), and turning about a pivot: the point `va` in the view of `a`, `vb` in the view of `b` (what the
// camera turns about: camera_pivot; zero turns it about its eye). That point goes in a straight line in the world, and
// is shown between where the two cameras show it. Blended element-wise, the world shrinks
// while the camera turns (by 1.5% halfway through a 20-degree turn: the picture pulsed), and a camera following the
// train turns about the train, which moves meanwhile.
// The translation is worked out from that point in the world once the 3x3 part is rounded, never blended as the game
// loads it: that is where the world's origin is in the view, hundreds of units away on the train, and the 3x3 part's
// rounding (half a 1/4096 step) times that distance put the eye up to a tenth of a unit off in every blended frame (1
// to 4 pixels of jitter while the camera turned). (Before, the point was found by a least-squares fit of the axis the
// camera turned about first, which failed its determinant test below about 5 degrees a scene: nearly every turn on the
// train was blended element-wise, with that rounding.)
// False when a matrix does not invert, or its rotation jumped (the caller then blends element-wise).
using Vec3 = std::array<double, 3>;
bool blend_camera(const std::vector<Entry>& a, size_t ia, std::vector<Entry>& out, size_t ib, double t, Vec3 va = {},
                  Vec3 vb = {}) {
    const uint8_t op = out[ib].op;
    int rows[3], trans;
    if (!linear_rows(op, rows)) return false;
    if (op == 0x16) trans = 12;
    else if (op == 0x17) trans = 9;
    else return false;
    Mat3 ra, rb;
    std::array<double, 3> ta, tb;
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            ra[r][k] = int32_t(a[ia + rows[r] + k].param) / 4096.0;
            rb[r][k] = int32_t(out[ib + rows[r] + k].param) / 4096.0;
        }
        ta[r] = int32_t(a[ia + trans + r].param) / 4096.0;
        tb[r] = int32_t(out[ib + trans + r].param) / 4096.0;
    }
    Mat3 ia_inv, ib_inv;
    if (!invert(ra, ia_inv) || !invert(rb, ib_inv)) return false;
    for (double* v : {&va[0], &va[1], &va[2], &vb[0], &vb[1], &vb[2]})
        if (!std::isfinite(*v)) *v = 0;
    // The pivot in the world, as each camera sees it: p R + t = va (vb).
    const std::array<double, 3> pa = vec_mul({va[0] - ta[0], va[1] - ta[1], va[2] - ta[2]}, ia_inv);
    const std::array<double, 3> pb = vec_mul({vb[0] - tb[0], vb[1] - tb[1], vb[2] - tb[2]}, ib_inv);
    switch (blend_linear(a, ia, out, ib, t)) {
    case Linear::Blended: break;
    case Linear::Jumped: return false;
    case Linear::Unsupported:  // (mirrored, or degenerate: the 3x3 part element-wise)
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 3; k++) {
                const double v = ra[r][k] + (rb[r][k] - ra[r][k]) * t;
                out[ib + rows[r] + k].param = uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0)));
            }
        break;
    }
    Mat3 rm;  // (as it was rounded)
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) rm[r][k] = int32_t(out[ib + rows[r] + k].param) / 4096.0;
    std::array<double, 3> p;
    for (int k = 0; k < 3; k++) p[k] = pa[k] + (pb[k] - pa[k]) * t;
    const std::array<double, 3> pm = vec_mul(p, rm);
    double want[3];  // (where the blended camera shows it: between where the two show it)
    for (int k = 0; k < 3; k++) want[k] = va[size_t(k)] + (vb[size_t(k)] - va[size_t(k)]) * t;
    for (int r = 0; r < 3; r++) {
        const double v = want[r] - pm[r];
        out[ib + trans + r].param = uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0)));
    }
    return true;
}

// A 4x3 affine matrix as the DS uses them: a point p is drawn at p R + t.
struct Affine {
    Mat3 r{};
    std::array<double, 3> t{};
};

// The matrix of a 4x4 or 4x3 load at e[i] (false for other commands).
bool read_affine(const std::vector<Entry>& e, size_t i, Affine& m) {
    int rows[3], trans;
    if (e[i].op == 0x16) trans = 12;
    else if (e[i].op == 0x17) trans = 9;
    else return false;
    linear_rows(e[i].op, rows);
    for (int k = 0; k < 3; k++) {
        for (int c = 0; c < 3; c++) m.r[k][c] = int32_t(e[i + rows[k] + c].param) / 4096.0;
        m.t[k] = int32_t(e[i + trans + k].param) / 4096.0;
    }
    return true;
}

void write_affine(std::vector<Entry>& e, size_t i, const Affine& m) {
    int rows[3];
    const int trans = e[i].op == 0x16 ? 12 : 9;
    linear_rows(e[i].op, rows);
    const auto fx = [](double v) { return uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0))); };
    for (int k = 0; k < 3; k++) {
        for (int c = 0; c < 3; c++) e[i + rows[k] + c].param = fx(m.r[k][c]);
        e[i + trans + k].param = fx(m.t[k]);
    }
}

// x then y: p (x y) = (p x) y.
Affine then(const Affine& x, const Affine& y) {
    Affine m;
    m.r = mul(x.r, y.r);
    m.t = vec_mul(x.t, y.r);
    for (int k = 0; k < 3; k++) m.t[k] += y.t[k];
    return m;
}

bool inverse(const Affine& x, Affine& m) {
    if (!invert(x.r, m.r)) return false;
    m.t = vec_mul(x.t, m.r);
    for (double& v : m.t) v = -v;
    return true;
}

// Whether the camera loaded at a[ia] / b[ib] jumped (a cut): its 3x3 part moved further than kJumpLinear in an
// element, or its eye further than kJumpTranslation, as the new camera sees it (where `b` draws the world point `a`
// draws at the view's origin; for a camera that does not turn, that is the change of its translation, as before). Not
// the change of its translation as loaded: that is where the world's origin is in the view, and it moves by the eye's
// distance from the origin times the turn. On the train, hundreds of units from the origin, a turn of a degree or two
// in one scene moved it more than 16 units: every scene of a turn round the train counted as a cut, shown as it was
// (30 fps steps among 60 fps ones), and with smooth cuts each one began a transition from the scene before, so the
// view stood still while the camera turned, then caught up.
bool camera_jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib) {
    const uint8_t op = b[ib].op;
    Affine ma, mb, ea;
    if (a[ia].op != op || !read_affine(a, ia, ma) || !read_affine(b, ib, mb) || !inverse(ma, ea)) return jumped(a, ia, b, ib);
    for (int k = 0; k < entry_count(op); k++) {  // the 3x3 part (and a 4x4's w column)
        const bool translation = (op == 0x17 && k >= 9) || (op == 0x16 && k >= 12 && k < 15);
        if (!translation && std::abs(int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param)) > kJumpLinear) return true;
    }
    // (ea.t: the world point `a` draws at the view's origin, its eye)
    const std::array<double, 3> eye_in_b = vec_mul(ea.t, mb.r);
    for (size_t k = 0; k < 3; k++)
        if (std::abs(eye_in_b[k] + mb.t[k]) > kJumpTranslation / 4096.0) return true;
    return false;
}

enum class World { Blended, Jumped, Unsupported };

// A matrix the game loads whole (not the camera, and not multiplied onto it): a billboard, or any object whose matrix
// the game made with the camera in it. Blended as itself, its turn and slide would be the view's (a straight line
// across the picture) while the world around it turns with the camera (blend_camera): trees and rocks slid against
// the ground while the train turned. Here it is taken back into the world with each scene's camera (M C^-1), blended
// there (the rotation along the shortest arc, the translation in a straight line in the world), and put in front of
// the blended camera.
// With `older` (where it was in the world in the scene before `a`), something faster than kJumpObject that keeps its
// speed is moving, not jumping (steady_motion).
bool steady_motion(double now, double change);
World blend_in_world(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib,
                     std::vector<Entry>& out, const Affine& cam_a, const Affine& cam_b, const Affine& cam_out, double t,
                     const std::array<double, 3>* older = nullptr) {
    Affine ma, mb, ca_inv, cb_inv;
    if (!read_affine(a, ia, ma) || !read_affine(b, ib, mb) || !inverse(cam_a, ca_inv) || !inverse(cam_b, cb_inv))
        return World::Unsupported;
    const Affine oa = then(ma, ca_inv), ob = then(mb, cb_inv);  // the object in the world
    double now = 0, change = 0;
    for (size_t k = 0; k < 3; k++) {
        now = std::max(now, std::abs(ob.t[k] - oa.t[k]));
        if (older) change = std::max(change, std::abs((ob.t[k] - oa.t[k]) - (oa.t[k] - (*older)[k])));
    }
    if (now > kJumpObject / 4096.0 && !(older && steady_motion(now, change))) return World::Jumped;  // (it jumped)
    Mat3 qa, qb;
    if (!rotation_of(oa.r, qa) || !rotation_of(ob.r, qb)) return World::Unsupported;
    if ((det(qa) < 0) != (det(qb) < 0)) return World::Unsupported;
    if (det(qa) < 0) {
        for (auto& row : qa)
            for (double& v : row) v = -v;
        for (auto& row : qb)
            for (double& v : row) v = -v;
    }
    const Mat3 sa = mul(oa.r, transpose(qa)), sb = mul(ob.r, transpose(qb));
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (std::abs(sb[i][j] - sa[i][j]) > kJumpStretch) return World::Jumped;
    Quat pa = to_quat(qa), pb = to_quat(qb);
    double dot = pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3];
    if (dot < 0) {
        for (double& v : pb) v = -v;
        dot = -dot;
    }
    if (2 * std::acos(std::min(1.0, dot)) > kJumpAngle) return World::Jumped;
    Quat q;
    if (dot > 0.9999) {
        for (int i = 0; i < 4; i++) q[i] = pa[i] + (pb[i] - pa[i]) * t;
    } else {
        const double half = std::acos(dot), sn = std::sin(half);
        const double wa = std::sin((1 - t) * half) / sn, wb = std::sin(t * half) / sn;
        for (int i = 0; i < 4; i++) q[i] = pa[i] * wa + pb[i] * wb;
    }
    const double len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= len;
    Mat3 st{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) st[i][j] = sa[i][j] + (sb[i][j] - sa[i][j]) * t;
    Affine o;
    o.r = mul(st, from_quat(q));
    for (int k = 0; k < 3; k++) o.t[k] = oa.t[k] + (ob.t[k] - oa.t[k]) * t;
    write_affine(out, ib, then(o, cam_out));
    return World::Blended;
}


// ---- Halfway switching: what is in one scene only ----

inline bool is_position_op(uint8_t op) { return op >= 0x23 && op <= 0x28; }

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

// The state a chunk inherits for its vertices from the stream before it, as commands to send first: the polygon and
// texture attributes, and the vertex colour and texture coordinates when its first vertex comes before its own.
// false when that state cannot be given by a command (a colour from lighting a normal: it depends on the matrices).
bool inherited_state(const std::vector<Entry>& e, size_t chunk_first, size_t chunk_end, std::vector<Entry>& out) {
    for (uint8_t op : {uint8_t(0x29), uint8_t(0x2A), uint8_t(0x2B)})
        if (const size_t i = last_before(e, chunk_first, op); i != SIZE_MAX) out.push_back(e[i]);
    bool colour = false, texcoord = false;
    for (size_t i = chunk_first; i < chunk_end && i < e.size(); i += std::max<size_t>(1, entry_count(e[i].op))) {
        const uint8_t op = e[i].op;
        colour |= op == 0x20 || op == 0x21;
        texcoord |= op == 0x22;
        if (!is_position_op(op)) continue;
        if (!colour) {
            const size_t c = last_before(e, chunk_first, 0x20), nrm = last_before(e, chunk_first, 0x21);
            if (nrm != SIZE_MAX && (c == SIZE_MAX || nrm > c)) return false;
            if (c != SIZE_MAX) out.push_back(e[c]);
        }
        if (!texcoord)
            if (const size_t t = last_before(e, chunk_first, 0x22); t != SIZE_MAX) out.push_back(e[t]);
        break;
    }
    return true;
}

// The most of `pairs` (in b's order) that are in a's order too: the chunks both scenes draw in the same order. The
// others are the same object drawn earlier or later (chunk_pairs), and bound no gap.
std::vector<std::pair<size_t, size_t>> in_order(const std::vector<std::pair<size_t, size_t>>& pairs) {
    std::vector<size_t> tail, from(pairs.size(), SIZE_MAX);  // tail[n]: the pair ending the best run of n + 1
    for (size_t k = 0; k < pairs.size(); k++) {
        const auto it = std::lower_bound(tail.begin(), tail.end(), pairs[k].first,
                                         [&](size_t t, size_t first) { return pairs[t].first < first; });
        if (it != tail.begin()) from[k] = *(it - 1);
        if (it == tail.end()) tail.push_back(k);
        else *it = k;
    }
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t k = tail.empty() ? SIZE_MAX : tail.back(); k != SIZE_MAX; k = from[k]) out.push_back(pairs[k]);
    std::reverse(out.begin(), out.end());
    return out;
}

// See blend(): before half way, what the newer scene has alone is left out and what the older one had alone is drawn,
// gap by gap between the aligned chunks, where that can be done exactly; a gap where it cannot is left as it is (a
// newer thing whose older one cannot be drawn would vanish for half the time).
void switch_halfway(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Chunk>& ca,
                    const std::vector<Chunk>& cb, const std::vector<std::pair<size_t, size_t>>& all_pairs,
                    std::vector<Entry>& out, Blend& result) {
    // (Too little in common is another scene, not motion: as PH-PC-Recomp, at least half of the newer one.)
    size_t matched = 0;
    for (const auto& [i, j] : all_pairs) matched += cb[j].entries;
    if (all_pairs.empty() || matched * 2 < b.size()) return;
    std::vector<size_t> pair_of_a(ca.size(), SIZE_MAX);
    std::vector<bool> b_matched(cb.size(), false);
    for (const auto& [i, j] : all_pairs) pair_of_a[i] = j, b_matched[j] = true;
    const std::vector<std::pair<size_t, size_t>> pairs = in_order(all_pairs);
    const std::vector<size_t> cia = chunk_of(a, ca), cib = chunk_of(b, cb);
    const std::vector<uint8_t> mode_a = modes_before(a), mode_b = modes_before(b);
    const std::vector<VertexList> la = vertex_lists(a), lb = vertex_lists(b);

    // Chunks of `a` that hold a whole vertex list of their own and nothing that changes state beyond the next chunk
    // (the matrix stack's position, the mode, lights): they can be drawn in another stream.
    std::vector<bool> a_has_list(ca.size(), false), a_split(ca.size(), false);
    for (const VertexList& l : la) {
        const size_t c0 = cia[l.first], c1 = cia[l.last];
        if (c0 == SIZE_MAX || c1 == SIZE_MAX) continue;
        a_has_list[c0] = true;
        if (c0 != c1 || a[l.first].op != 0x40)
            for (size_t c = c0; c <= c1; c++) a_split[c] = true;
    }
    const auto a_drawable = [&](size_t i, size_t j1) {
        const Chunk& c = ca[i];
        if (a_split[i] || c.entries == 0) return false;
        const uint8_t first = a[c.first].op;
        if (first != 0x14 && first != 0x15 && first != 0x16 && first != 0x17) return false;  // (sets the matrix whole)
        const uint8_t m = mode_a[c.first];
        if ((m != 1 && m != 2) || m != mode_b[cb[j1].first]) return false;
        for (size_t x = c.first; x < c.first + c.entries; x += std::max<size_t>(1, entry_count(a[x].op))) {
            const uint8_t op = a[x].op;
            const bool ok = op == 0x14 || op == 0x15 || (op >= 0x16 && op <= 0x1C) || (op >= 0x20 && op <= 0x2B) ||
                            op == 0x40 || op == 0x41;
            if (!ok) return false;
            if (op != 0x14) continue;
            // A restored matrix is the same one in both streams: stored by chunks that align (the camera).
            const int slot = int(a[x].param & 0x1F);
            const size_t sa = last_before(a, c.first, 0x13, slot), sb = last_before(b, cb[j1].first, 0x13, slot);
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
            bool whole = in0 && in1, moved = whole;
            for (size_t c = c0; c <= c1; c++) whole = whole && !b_matched[c], moved = moved && b_matched[c];
            if (moved) continue;  // (in both scenes, drawn in another order)
            if (whole) gone.push_back(&l);
            else bad = true;  // (shared with an aligned chunk)
        }
        std::vector<size_t> back;  // the older scene's chunks to draw
        for (size_t i = ai0; i < ai1; i++)
            if (a_has_list[i] && pair_of_a[i] == SIZE_MAX) back.push_back(i);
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
                for (size_t i : back) {
                    if (bad) break;
                    if (!a_drawable(i, j1)) {
                        bad = true;
                        break;
                    }
                    std::vector<Entry> pre;
                    if (!inherited_state(a, ca[i].first, ca[i].first + ca[i].entries, pre)) {
                        bad = true;
                        break;
                    }
                    ins.insert(ins.end(), pre.begin(), pre.end());
                    ins.insert(ins.end(), a.begin() + ptrdiff_t(ca[i].first), a.begin() + ptrdiff_t(ca[i].first + ca[i].entries));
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
    std::vector<Entry> next;
    next.reserve(out.size() + 64);
    for (size_t j = 0; j < cb.size(); j++) {
        next.insert(next.end(), insert_before[j].begin(), insert_before[j].end());
        for (size_t x = cb[j].first; x < cb[j].first + cb[j].entries && x < out.size(); x++)
            if (!drop[x]) next.push_back(out[x]);
    }
    out = std::move(next);
    result.dropped = dropped;
    result.restored = restored;
}

}  // namespace

namespace {
double middle_depth(const std::vector<Entry>& e);
double pivot_depth(const std::vector<Entry>& e);
void camera_pivot(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<size_t>& to_a, Vec3& va,
                  Vec3& vb);
// The matrix commands that made a position matrix, in order (at most 12, as draws() keeps them).
struct Chain {
    std::array<uint32_t, 12> at{};
    size_t n = 0;
};
// Each draw of a stream (its BEGIN_VTXS) with its Chain: draws() without the matrices (it runs for every blend whose
// chunks do not all pair, and in Free mode that is every frame shown).
std::vector<std::pair<size_t, Chain>> draw_chains(const std::vector<Entry>& e) {
    std::vector<std::pair<size_t, Chain>> out;
    std::array<Chain, 32> stack{};
    Chain chain;
    int sp = 0, mode = 0;
    bool want = false;
    size_t begin = 0;
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = size_t(entry_count(op));
        if (i + n > e.size()) break;
        const bool position = mode == 1 || mode == 2;
        switch (op) {
        case 0x10: mode = int(e[i].param & 3); break;
        case 0x11:
            if (position) stack[size_t(sp & 31)] = chain, sp = std::min(sp + 1, 31);
            break;
        case 0x12:
            if (position) {
                int k = int(e[i].param & 63);
                if (k >= 32) k -= 64;
                sp = std::clamp(sp - k, 0, 31);
                chain = stack[size_t(sp)];
            }
            break;
        case 0x13: if (position) stack[e[i].param & 31] = chain; break;
        case 0x14: if (position) chain = stack[e[i].param & 31]; break;
        case 0x15: case 0x16: case 0x17:
            if (position) chain.at[0] = uint32_t(i), chain.n = 1;
            break;
        case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C:
            if (position && chain.n < chain.at.size()) chain.at[chain.n++] = uint32_t(i);
            break;
        case 0x40: want = true, begin = i; break;
        default:
            if (want && op >= 0x23 && op <= 0x28) want = false, out.push_back({begin, chain});
            break;
        }
        i += n;
    }
    return out;
}

// The matrix commands that place a paired object, where they are outside the paired chunks: as pairs (index in `a`,
// index in `b`), each command once, and added to `to_a` (b's entries to a's, the paired chunks already in it).
// An object's matrices are not always in its own chunk: the train is placed (a translation, turns and scales onto a
// copy of the camera) in the run of commands before its body, and when something new is drawn just before it (a
// sparkle or a puff of smoke, between a push and a pop), that run splits differently from the scene before and pairs
// with nothing. The body was blended and its placement left as in the new scene: drawn from the blended camera, the
// train was three to four pixels off on that frame, and back on the next (a jolt every few seconds at full speed).
// Here each draw of a paired chunk follows its chain: where the draw it is paired with was made by the same commands
// in the same order, the commands of the two chains are paired, one by one (not where two draws disagree about one).
std::vector<std::pair<size_t, size_t>> map_chains(const std::vector<Entry>& a, const std::vector<Entry>& b,
                                                  std::vector<size_t>& to_a) {
    const auto chains_a = draw_chains(a), chains_b = draw_chains(b);
    std::vector<const Chain*> chain_at(a.size(), nullptr);
    for (const auto& [i, c] : chains_a) chain_at[i] = &c;
    constexpr size_t kConflict = SIZE_MAX - 1;
    std::vector<size_t> found(b.size(), SIZE_MAX);
    for (const auto& [jb, cb] : chains_b) {
        const size_t ja = to_a[jb];
        if (ja >= a.size() || !chain_at[ja] || chain_at[ja]->n != cb.n) continue;
        const Chain& ca = *chain_at[ja];
        bool same = true;
        for (size_t p = 0; p < cb.n && same; p++) same = a[ca.at[p]].op == b[cb.at[p]].op;
        if (!same) continue;
        for (size_t p = 0; p < cb.n; p++) {
            const size_t ib = cb.at[p], ia = ca.at[p];
            if (to_a[ib] == SIZE_MAX) found[ib] = found[ib] == SIZE_MAX || found[ib] == ia ? ia : kConflict;
        }
    }
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t jb = 0; jb < b.size(); jb++) {
        if (found[jb] >= kConflict) continue;
        const size_t ja = found[jb], n = size_t(entry_count(b[jb].op));
        if (jb + n > b.size() || ja + n > a.size()) continue;
        for (size_t k = 0; k < n; k++) to_a[jb + k] = ja + k;
        out.push_back({ja, jb});
    }
    return out;
}
}  // namespace

namespace {
// The pairing of match(), without the camera's pivot (entry_map needs only the commands).
Match pair_commands(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    Match m;
    m.ca = chunks(a), m.cb = chunks(b);
    m.pairs = chunk_pairs(a, b, m.ca, m.cb);
    m.to_a.assign(b.size(), SIZE_MAX);
    for (const auto& [i, j] : m.pairs)
        for (size_t k = 0; k < m.cb[j].entries; k++) m.to_a[m.cb[j].first + k] = m.ca[i].first + k;
    if (m.pairs.size() < m.cb.size()) m.chains = map_chains(a, b, m.to_a);  // (when every chunk is paired, so is every chain)
    return m;
}
}  // namespace

Match match(const std::vector<Entry>& a, const std::vector<Entry>& b) {
    Match m = pair_commands(a, b);
    camera_pivot(a, b, m.to_a, m.pivot_a, m.pivot_b);
    return m;
}

std::vector<size_t> entry_map(const std::vector<Entry>& a, const std::vector<Entry>& b) { return pair_commands(a, b).to_a; }

namespace {

// The parameters of a matrix command that hold its translation.
bool translation_params(uint8_t op, int& first, int& count) {
    switch (op) {
    case 0x1C: first = 0, count = 3; return true;
    case 0x17: case 0x19: first = 9, count = 3; return true;
    case 0x16: case 0x18: first = 12, count = 3; return true;
    default: return false;
    }
}

// A slot that moves further than this in one scene, at a speed this much off the one it had, was taken by another
// object (blend's `older`).
constexpr int64_t kReuseMove = 0x1000;  // 1 unit

}  // namespace

namespace {
// Whether something that moved `now` in a scene (further than kJumpObject), `change` off the step it took the scene
// before, keeps its speed: a quarter of it (the train at full speed, five units a scene and more, round a curve).
// Then it is moving, not jumping, and is blended: left as in the new scene, the train was drawn a scene ahead of the
// camera that follows it, half a scene's travel to and fro at 30 Hz (pixels at the front of the picture).
bool steady_motion(double now, double change) { return 4 * change <= now; }
}  // namespace

Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            std::vector<char>* why, const std::vector<Entry>* older, const std::vector<size_t>* a_to_older,
            const Match* given) {
    if (why) why->assign(b.size(), 0);
    const auto mark = [&](size_t i, char c) {
        if (why && i < why->size()) (*why)[i] = c;
    };
    // A camera cut: show the new scene as it is.
    const size_t cam_a = camera_load(a), cam_b = camera_load(b);
    if (cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
        cam_b + entry_count(b[cam_b].op) <= b.size() &&
        cam_a + entry_count(a[cam_a].op) <= a.size() && camera_jumped(a, cam_a, b, cam_b)) {
        return {0, 0, true};
    }
    if (projection_jumped(a, b)) return {0, 0, true};
    Match worked_out;
    if (!given) worked_out = pair_commands(a, b);  // (the pivot only if the camera moved, below)
    const Match& m = given ? *given : worked_out;
    const auto lerp = [&](uint32_t x, uint32_t y) {
        const int64_t from = int32_t(y), to = int32_t(x);  // from the new scene back towards the old one
        return uint32_t(int32_t(from + (to - from) * (den - num) / den));
    };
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
    const auto lerp_tex = [&](int32_t from, int32_t d) {  // from the new value back by d (the old one's difference)
        return int32_t(from - int64_t(d) * (den - num) / den);
    };
    // Texture coordinates that slid between the scenes (scrolling sea, sky and spray) are blended; ones that jumped
    // (an animation swapping pictures in one sheet) are not. A slide is less than half the polygon's own span of the
    // texture, the short way round a repeating texture. From LinkFarore's PH-PC-Recomp (runtime/src/interp3d.c,
    // render_pair; GPL-2.0-or-later). Returns whether it changed the command.
    const auto blend_texcoord = [&](size_t ja, size_t jb) {
        const uint32_t pa = a[ja].param, pb = b[jb].param;
        if (pa == pb) return false;
        const Span& sp = spans[list[jb]];
        const int32_t span_s = sp.s1 >= sp.s0 ? std::max(16, sp.s1 - sp.s0) : 16;
        const int32_t span_t = sp.t1 >= sp.t0 ? std::max(16, sp.t1 - sp.t0) : 16;
        const uint32_t tp = tex[jb];
        const int32_t sa = int16_t(pa & 0xFFFF), ta = int16_t(pa >> 16);
        const int32_t sb = int16_t(pb & 0xFFFF), tb = int16_t(pb >> 16);
        int32_t ds = sb - sa, dt = tb - ta;
        const auto short_way = [](int32_t& d, int32_t size) {
            d %= size;
            if (d > size / 2) d -= size;
            if (d < -size / 2) d += size;
        };
        if (tp & (1u << 16)) short_way(ds, 16 * (8 << ((tp >> 20) & 7)));  // (repeating in s: the width in 12.4)
        if (tp & (1u << 17)) short_way(dt, 16 * (8 << ((tp >> 23) & 7)));
        if (std::abs(ds) * 2 > span_s || std::abs(dt) * 2 > span_t) return false;
        const int32_t s = lerp_tex(sb, ds), t = lerp_tex(tb, dt);
        out[jb].param = (uint32_t(uint16_t(int16_t(t))) << 16) | uint16_t(int16_t(s));
        return true;
    };
    size_t blended = 0, snapped = 0;
    // Blends the matrix commands and texture coordinates of a run of commands that is the same in both scenes.
    // The game loads its camera again and again in one scene (Spirit Tracks: some fifteen times, before groups of
    // objects). Every copy is blended as the camera is, so that what is drawn after each stays with the rest of the
    // world while the camera turns (blended as an object, a copy's turn was another, and its objects slid against the
    // world).
    const auto is_camera = [&](size_t ja, size_t jb) {
        if (cam_a == SIZE_MAX || cam_b == SIZE_MAX || b[jb].op != b[cam_b].op || a[ja].op != a[cam_a].op) return false;
        const size_t len = size_t(entry_count(b[jb].op));
        if (jb + len > b.size() || ja + len > a.size() || cam_a + len > a.size() || cam_b + len > b.size()) return false;
        for (size_t p = 0; p < len; p++)
            if (b[jb + p].param != b[cam_b + p].param || a[ja + p].param != a[cam_a + p].param) return false;
        return true;
    };
    Affine cam_a_m, cam_b_m;
    const bool have_cameras = cam_a != SIZE_MAX && cam_b != SIZE_MAX && a[cam_a].op == b[cam_b].op &&
                              cam_a + entry_count(a[cam_a].op) <= a.size() && cam_b + entry_count(b[cam_b].op) <= b.size() &&
                              read_affine(a, cam_a, cam_a_m) && read_affine(b, cam_b, cam_b_m);
    // The camera is blended first, on its own: whatever is drawn after it (or after a copy of it) needs it blended,
    // even where the streams do not line up around it. (When an object comes or goes, the run of commands around the
    // camera, or one of its copies, can differ in length between the scenes and is not aligned: left as in `b`, it put
    // everything drawn after it one scene ahead of the rest, which jumped while the camera turned.)
    const size_t cam_len = have_cameras ? size_t(entry_count(b[cam_b].op)) : 0;
    bool cam_changed = false;
    for (size_t p = 0; p < cam_len; p++) cam_changed |= a[cam_a + p].param != b[cam_b + p].param;
    char cam_how = 0;
    if (cam_changed) {
        Vec3 va, vb;
        if (given) va = given->pivot_a, vb = given->pivot_b;
        else camera_pivot(a, b, m.to_a, va, vb);
        if (blend_camera(a, cam_a, out, cam_b, double(num) / den, va, vb)) {
            cam_how = 'C';
        } else {
            // (A matrix that does not invert, or a rotation that jumped: element-wise.)
            for (size_t p = 0; p < cam_len; p++) out[cam_b + p].param = lerp(a[cam_a + p].param, b[cam_b + p].param);
            cam_how = 'X';
        }
        for (size_t p = 0; p < cam_len; p++) blended += a[cam_a + p].param != b[cam_b + p].param;
        mark(cam_b, cam_how);
    }
    // Whether the matrix command at b[jb] is a copy of the camera (the same command and parameters).
    const auto camera_copy = [&](size_t jb) {
        if (!cam_how || jb == cam_b || b[jb].op != b[cam_b].op || jb + cam_len > b.size()) return false;
        for (size_t p = 0; p < cam_len; p++)
            if (b[jb + p].param != b[cam_b + p].param) return false;
        return true;
    };
    std::vector<bool> done(cam_how ? b.size() : 0, false);
    const auto copy_camera = [&](size_t jb) {
        for (size_t p = 0; p < cam_len; p++) out[jb + p].param = out[cam_b + p].param;
        done[jb] = true;
        mark(jb, cam_how == 'C' ? 'c' : 'x');
    };
    // How the object matrix at a[ja] / b[jb] moves: `now` the largest step of its translation from `a` to `b`,
    // `change` how far that is from the step it took from `older` to `a`. False without the scene before.
    const auto motion = [&](size_t ja, size_t jb, int64_t& now, int64_t& change) {
        int first, count;
        if (!older || !a_to_older || ja >= a_to_older->size() || !translation_params(b[jb].op, first, count)) return false;
        const size_t jo = (*a_to_older)[ja];
        if (jo == SIZE_MAX || jo + size_t(first + count) > older->size() || (*older)[jo].op != a[ja].op) return false;
        now = change = 0;
        for (int k = first; k < first + count; k++) {
            const int64_t v0 = int64_t(int32_t(a[ja + k].param)) - int32_t((*older)[jo + k].param);
            const int64_t v1 = int64_t(int32_t(b[jb + k].param)) - int32_t(a[ja + k].param);
            now = std::max<int64_t>(now, std::abs(v1));
            change = std::max<int64_t>(change, std::abs(v1 - v0));
        }
        return true;
    };
    // Whether the object matrix at a[ja] / b[jb] is left as in `b`: its 3x3 part jumped (unless `outside_3x3`); it moved
    // further than kJumpObject, unless it keeps its speed (steady_motion: a fast train); or it moved more than a unit
    // with a speed more than a unit off the one it had from `older` to `a`: a moving object keeps its speed, a slot
    // given to another object does not (standing still, then a jump; or a forest's slots, each a different tree every
    // scene).
    const auto snaps = [&](size_t ja, size_t jb, bool outside_3x3) {
        if (!outside_3x3 && jumped(a, ja, out, jb, false, INT32_MAX)) return true;
        int64_t now = 0, change = 0;
        const bool known = motion(ja, jb, now, change);
        if (jumped(a, ja, out, jb, /*outside_3x3=*/true, kJumpObject))
            return !(known && now > kJumpObject && steady_motion(double(now), double(change)));
        return known && now > kReuseMove && change > kReuseMove;
    };
    // The scene before `a`'s camera, for where a whole-loaded object was in the world then (blend_in_world).
    Affine older_view;  // (its camera inverted)
    bool have_older_view = false;
    if (older && a_to_older) {
        const size_t co = camera_load(*older);
        Affine m;
        have_older_view = co != SIZE_MAX && co + size_t(entry_count((*older)[co].op)) <= older->size() &&
                          read_affine(*older, co, m) && inverse(m, older_view);
    }
    const auto older_place = [&](size_t ja, std::array<double, 3>& t) {
        if (!have_older_view || ja >= a_to_older->size()) return false;
        const size_t jo = (*a_to_older)[ja];
        Affine m;
        if (jo == SIZE_MAX || jo + size_t(entry_count(a[ja].op)) > older->size() || (*older)[jo].op != a[ja].op ||
            !read_affine(*older, jo, m))
            return false;
        t = then(m, older_view).t;
        return true;
    };
    const auto blend_range = [&](size_t ia, size_t ib, size_t n) {
        for (size_t k = 0; k < n;) {
            const uint8_t op = out[ib + k].op;
            const size_t len = std::min<size_t>(entry_count(op), n - k);
            const size_t ja = ia + k, jb = ib + k;
            k += len;
            if (op == 0x22) {
                blended += blend_texcoord(ja, jb);
                continue;
            }
            if (!is_matrix_param_op(op) || len != size_t(entry_count(op))) continue;
            bool changed = false;
            for (size_t p = 0; p < len; p++) changed |= a[ja + p].param != b[jb + p].param;
            if (!changed) {
                mark(jb, '=');
                continue;
            }
            // Object matrices turn along the shortest arc; the camera too, about the point it looks at (blend_camera,
            // above).
            int rows[3];
            Linear linear = Linear::Unsupported;
            const bool camera = jb == cam_b || is_camera(ja, jb);
            if (camera && cam_how) {  // (blended above)
                if (jb != cam_b) {
                    copy_camera(jb);
                    for (size_t p = 0; p < len; p++) blended += a[ja + p].param != b[jb + p].param;
                }
                continue;
            }
            if (camera) mark(jb, 'X');
            // A whole matrix loaded after the camera: blended in the world, before the blended camera.
            if ((op == 0x16 || op == 0x17) && (mode[jb] == 1 || mode[jb] == 2) && have_cameras && jb > cam_b) {
                Affine cam_out;
                read_affine(out, cam_b, cam_out);
                std::array<double, 3> was;
                const World w = blend_in_world(a, ja, b, jb, out, cam_a_m, cam_b_m, cam_out, double(num) / den,
                                               older_place(ja, was) ? &was : nullptr);
                if (w == World::Blended) {
                    for (size_t p = 0; p < len; p++) blended += out[jb + p].param != b[jb + p].param;
                    mark(jb, 'W');
                    continue;
                }
                if (w == World::Jumped) {
                    ++snapped;
                    mark(jb, 'w');
                    continue;
                }
            }
            if ((mode[jb] == 1 || mode[jb] == 2) && jb != cam_b && !is_camera(ja, jb) && linear_rows(op, rows)) {
                if (snaps(ja, jb, /*outside_3x3=*/true)) {
                    ++snapped;
                    mark(jb, 'S');
                    continue;
                }
                linear = blend_linear(a, ja, out, jb, double(num) / den);
                if (linear == Linear::Jumped) {
                    ++snapped;
                    mark(jb, 'S');
                    continue;
                }
            }
            const bool object = (mode[jb] == 1 || mode[jb] == 2) && !camera;
            if (linear == Linear::Unsupported && (object ? snaps(ja, jb, false) : jumped(a, ja, out, jb, false, kJumpTranslation))) {
                ++snapped;
                mark(jb, 'S');
                continue;
            }
            if (!camera) mark(jb, linear == Linear::Blended ? 'L' : 'E');
            for (size_t p = 0; p < len; p++) {
                if (a[ja + p].param == b[jb + p].param) continue;
                ++blended;
                const auto in_row = [&](int r) { return p >= size_t(rows[r]) && p < size_t(rows[r]) + 3; };
                const bool in_3x3 = linear == Linear::Blended && (in_row(0) || in_row(1) || in_row(2));
                if (!in_3x3) out[jb + p].param = lerp(a[ja + p].param, b[jb + p].param);
            }
        }
    };
    for (const auto& [i, j] : m.pairs) blend_range(m.ca[i].first, m.cb[j].first, m.cb[j].entries);
    // The matrices that place a paired object outside the paired chunks (map_chains: the train, when something new
    // is drawn just before it).
    for (const auto& [ja, jb] : m.chains)
        if (is_matrix_param_op(b[jb].op)) blend_range(ja, jb, size_t(entry_count(b[jb].op)));
    // The copies of the camera where the streams did not line up.
    if (cam_how)
        for (size_t i = 0; i < b.size(); i += entry_count(b[i].op))
            if (!done[i] && (mode[i] == 1 || mode[i] == 2) && camera_copy(i)) {
                copy_camera(i);
                blended += cam_len;
            }
    Blend result{blended, snapped, false};
    if (int64_t(num) * 2 < den) switch_halfway(a, b, m.ca, m.cb, m.pairs, out, result);
    return result;
}

// ---------------------------------------------------------------------------------------------------------------
// Debugging: where the draws of a blended scene end up on screen (trace_blend)

namespace {

using Mat4 = std::array<std::array<double, 4>, 4>;

Mat4 identity4() {
    Mat4 m{};
    for (int i = 0; i < 4; i++) m[size_t(i)][size_t(i)] = 1;
    return m;
}

Mat4 mul4(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (size_t i = 0; i < 4; i++)
        for (size_t j = 0; j < 4; j++)
            for (size_t k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}

// A draw: the first vertex after a BEGIN_VTXS, on screen.
struct Draw {
    size_t index = 0;            // its BEGIN_VTXS
    double x = 0, y = 0, w = 0;  // screen pixels, and the clip w (behind the eye when <= 0)
    uint32_t tex = 0, attr = 0;
    std::vector<size_t> chain;     // the matrix commands that made the position matrix, in order
    std::array<double, 3> view{};  // the vertex in view space (position matrix only)
    Mat4 pos{};                    // the position matrix
    bool ortho = false;            // drawn with an orthographic projection (a title logo, a menu's quill: not the scene)
};

// Runs a stream's matrix stacks (projection and position; the vector and texture matrices do not move vertices).
std::vector<Draw> draws(const std::vector<Entry>& e) {
    std::vector<Draw> out;
    Mat4 proj = identity4(), pos = identity4(), proj_saved = identity4();
    std::array<Mat4, 32> stack;
    std::array<std::vector<size_t>, 32> stack_chain;
    std::vector<size_t> chain;
    int sp = 0, mode = 0;
    uint32_t tex = 0, attr = 0, pending_attr = 0;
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
                stack[size_t(sp & 31)] = pos, stack_chain[size_t(sp & 31)] = chain;
                sp = std::min(sp + 1, 31);
            }
            break;
        case 0x12:
            if (mode == 0) proj = proj_saved;
            else if (mode != 3) {
                int k = int(e[i].param & 63);
                if (k >= 32) k -= 64;
                sp = std::clamp(sp - k, 0, 31);
                pos = stack[size_t(sp)], chain = stack_chain[size_t(sp)];
            }
            break;
        case 0x13:
            if (mode == 0) proj_saved = proj;
            else if (mode != 3) stack[e[i].param & 31] = pos, stack_chain[e[i].param & 31] = chain;
            break;
        case 0x14:
            if (mode == 0) proj = proj_saved;
            else if (mode != 3) pos = stack[e[i].param & 31], chain = stack_chain[e[i].param & 31];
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
            for (size_t k = 0; k < 3; k++) m[k][k] = param(i + k);
            mult = true;
            break;
        case 0x1C:
            for (size_t k = 0; k < 3; k++) m[3][k] = param(i + k);
            mult = true;
            break;
        case 0x29: pending_attr = e[i].param; break;
        case 0x2A: tex = e[i].param; break;
        case 0x40:
            want = true, begin = i, attr = pending_attr;
            break;
        case 0x23:
            v[0] = int16_t(e[i].param & 0xFFFF), v[1] = int16_t(e[i].param >> 16), v[2] = int16_t(e[i + 1].param & 0xFFFF);
            break;
        case 0x24:
            for (size_t k = 0; k < 3; k++) {
                int x = int((e[i].param >> (10 * k)) & 0x3FF);
                if (x >= 512) x -= 1024;
                v[k] = x * 64;
            }
            break;
        case 0x25: v[0] = int16_t(e[i].param & 0xFFFF), v[1] = int16_t(e[i].param >> 16); break;
        case 0x26: v[0] = int16_t(e[i].param & 0xFFFF), v[2] = int16_t(e[i].param >> 16); break;
        case 0x27: v[1] = int16_t(e[i].param & 0xFFFF), v[2] = int16_t(e[i].param >> 16); break;
        case 0x28:
            for (size_t k = 0; k < 3; k++) {
                int x = int((e[i].param >> (10 * k)) & 0x3FF);
                if (x >= 512) x -= 1024;
                v[k] += x / 8;
            }
            break;
        default: break;
        }
        if (load || mult) {
            if (mode == 0) proj = load ? m : mul4(m, proj);
            else if (mode != 3) {
                pos = load ? m : mul4(m, pos);
                if (load) chain.clear();
                if (chain.size() < 12) chain.push_back(i);
            }
        }
        if (want && op >= 0x23 && op <= 0x28) {
            want = false;
            const std::array<double, 4> p{v[0] / 4096.0, v[1] / 4096.0, v[2] / 4096.0, 1};
            std::array<double, 4> vw{}, c{};
            for (size_t j = 0; j < 4; j++)
                for (size_t k = 0; k < 4; k++) vw[j] += p[k] * pos[k][j];
            for (size_t j = 0; j < 4; j++)
                for (size_t k = 0; k < 4; k++) c[j] += vw[k] * proj[k][j];
            Draw d;
            d.index = begin, d.tex = tex, d.attr = attr, d.chain = chain, d.w = c[3];
            d.view = {vw[0], vw[1], vw[2]};
            d.pos = pos;
            d.ortho = std::abs(proj[2][3]) < 1e-6;  // (w does not grow with the distance)
            if (std::abs(c[3]) > 1e-9) d.x = (c[0] / c[3] + 1) * 128, d.y = (1 - c[1] / c[3]) * 96;
            out.push_back(d);
        }
        i += n;
    }
    return out;
}

}  // namespace

std::string trace_blend(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Entry>& out,
                        double t, const std::vector<char>& why, double threshold, const std::vector<double>* prev_out,
                        std::vector<double>* this_out) {
    const std::vector<size_t> to_a = entry_map(a, b);
    const std::vector<Draw> da = draws(a), db = draws(b), dout = draws(out);
    std::vector<const Draw*> a_at(a.size(), nullptr);
    for (const Draw& d : da) a_at[d.index] = &d;
    std::string text;
    char line[512];
    int total = 0, matched = 0, off = 0;
    double worst = 0;
    if (this_out) this_out->assign(2 * b.size(), std::nan(""));
    struct Jerk {
        double jerk, step;
        const Draw* d;
        double p[4][2];
    };
    std::vector<Jerk> jerks;
    const auto on_screen = [](const Draw& d) { return d.w > 0 && d.x > -60 && d.x < 316 && d.y > -20 && d.y < 212; };
    for (size_t k = 0; k < db.size() && k < dout.size(); k++) {
        const Draw& nb = db[k];
        const Draw& no = dout[k];
        ++total;
        if (this_out && nb.index == no.index && no.w > 0) (*this_out)[2 * no.index] = no.x, (*this_out)[2 * no.index + 1] = no.y;
        if (nb.index != no.index || to_a[nb.index] == SIZE_MAX || !a_at[to_a[nb.index]]) continue;
        const Draw& na = *a_at[to_a[nb.index]];
        ++matched;
        if (na.w <= 0 || nb.w <= 0 || no.w <= 0) continue;
        const size_t ia = to_a[nb.index];
        if (prev_out && 2 * ia + 1 < prev_out->size() && !std::isnan((*prev_out)[2 * ia]) && on_screen(na) && on_screen(nb) &&
            on_screen(no)) {
            Jerk j{};
            const double p[4][2] = {{(*prev_out)[2 * ia], (*prev_out)[2 * ia + 1]}, {na.x, na.y}, {no.x, no.y}, {nb.x, nb.y}};
            std::memcpy(j.p, p, sizeof p);
            for (int s = 0; s < 2; s++)
                for (int c = 0; c < 2; c++) {
                    const double d1 = p[s + 1][c] - p[s][c], d2 = p[s + 2][c] - p[s + 1][c];
                    j.jerk = std::max(j.jerk, std::abs(d2 - d1));
                    j.step = std::max(j.step, std::abs(d2));
                }
            j.d = &nb;
            jerks.push_back(j);
        }
        const double ex = na.x + (nb.x - na.x) * t, ey = na.y + (nb.y - na.y) * t;
        const double err = std::max(std::abs(no.x - ex), std::abs(no.y - ey));
        const double moved = std::max(std::abs(nb.x - na.x), std::abs(nb.y - na.y));
        if (err <= threshold) continue;
        ++off;
        worst = std::max(worst, err);
        std::snprintf(line, sizeof line,
                      "  draw @%zu tex %08x attr %08x: a (%.1f,%.1f) b (%.1f,%.1f) out (%.1f,%.1f) expected (%.1f,%.1f) "
                      "err %.1f moved %.1f | view z a %.2f b %.2f out %.2f | chain",
                      nb.index, nb.tex, nb.attr, na.x, na.y, nb.x, nb.y, no.x, no.y, ex, ey, err, moved, na.view[2],
                      nb.view[2], no.view[2]);
        text += line;
        for (size_t c : nb.chain) {
            const char w = c < why.size() && why[c] ? why[c] : '-';
            std::snprintf(line, sizeof line, " %02x@%zu[%c]", b[c].op, c, w);
            text += line;
        }
        text += '\n';
    }
    // Animated draws (a skeleton: 4x3 multiplies on the object) change speed as their animation does; the rest is the
    // world and whole objects, whose steps should be even unless the camera or the object accelerates.
    const auto animated = [&](const Draw& d) {
        for (size_t c : d.chain)
            if (b[c].op == 0x19) return true;
        return false;
    };
    for (int kind = 0; kind < 2; kind++) {
        std::vector<double> v;
        int over[4] = {};
        for (const Jerk& j : jerks) {
            if (animated(*j.d) != (kind == 1)) continue;
            v.push_back(j.jerk);
            over[0] += j.jerk > 0.1, over[1] += j.jerk > 0.5, over[2] += j.jerk > 1, over[3] += j.jerk > 2;
        }
        if (v.empty()) continue;
        std::sort(v.begin(), v.end());
        std::snprintf(line, sizeof line,
                      "  smooth %s: %zu draws, change in step median %.2f px, p90 %.2f, p99 %.2f, max %.2f; over 0.1 px %d, "
                      "0.5 px %d, 1 px %d, 2 px %d\n",
                      kind ? "animated" : "world", v.size(), v[v.size() / 2], v[v.size() * 9 / 10], v[v.size() * 99 / 100],
                      v.back(), over[0], over[1], over[2], over[3]);
        text += line;
    }
    if (!jerks.empty()) {
        std::sort(jerks.begin(), jerks.end(), [](const Jerk& x, const Jerk& y) { return x.jerk > y.jerk; });
        for (size_t k = 0; k < jerks.size() && k < 5 && jerks[k].jerk > 1; k++) {
            const Jerk& j = jerks[k];
            std::snprintf(line, sizeof line,
                          "  jerky @%zu tex %08x attr %08x: change %.2f step %.2f: (%.2f,%.2f) (%.2f,%.2f) [%.2f,%.2f] "
                          "(%.2f,%.2f) | chain",
                          j.d->index, j.d->tex, j.d->attr, j.jerk, j.step, j.p[0][0], j.p[0][1], j.p[1][0], j.p[1][1],
                          j.p[2][0], j.p[2][1], j.p[3][0], j.p[3][1]);
            text += line;
            for (size_t c : j.d->chain) {
                const char w = c < why.size() && why[c] ? why[c] : '-';
                std::snprintf(line, sizeof line, " %02x@%zu[%c]", b[c].op, c, w);
                text += line;
            }
            text += '\n';
        }
    }
    int counts[128] = {};
    for (char c : why)
        if (c > 0) ++counts[int(c)];
    std::snprintf(line, sizeof line,
                  "  summary: %d draws, %d matched, %d off by more than %.0f px (worst %.1f); matrices C%d c%d W%d w%d L%d "
                  "E%d S%d =%d X%d\n",
                  total, matched, off, threshold, worst, counts['C'], counts['c'], counts['W'], counts['w'], counts['L'],
                  counts['E'], counts['S'], counts['='], counts['X']);
    return line + text;
}


namespace {

// The view depth of what is drawn at the middle of the picture (the median of the draws within a sixth of the
// screen of its centre), or NaN when too little is there.
double middle_depth(const std::vector<Entry>& e) {
    std::vector<double> z;
    for (const Draw& d : draws(e))
        if (d.w > 0 && std::abs(d.x - 128) < 43 && std::abs(d.y - 96) < 32) z.push_back(d.view[2]);
    if (z.empty()) return std::nan("");
    std::nth_element(z.begin(), z.begin() + long(z.size() / 2), z.end());
    return z[z.size() / 2];
}

// The depth the camera turns about (blend_camera): what is in the middle of the picture; with nothing there (the train
// low in the picture, open country in the middle), the median of what is on screen; with nothing on screen, the eye.
double pivot_depth(const std::vector<Entry>& e) {
    std::vector<double> mid, all;
    for (const Draw& d : draws(e)) {
        if (d.w <= 0 || d.x < 0 || d.x >= 256 || d.y < 0 || d.y >= 192) continue;
        all.push_back(d.view[2]);
        if (std::abs(d.x - 128) < 43 && std::abs(d.y - 96) < 32) mid.push_back(d.view[2]);
    }
    std::vector<double>& z = mid.empty() ? all : mid;
    if (z.empty()) return 0;
    std::nth_element(z.begin(), z.begin() + long(z.size() / 2), z.end());
    return z[z.size() / 2];
}

// What the camera turns about (blend_camera), in the views of `a` and `b`: what stays where it is on screen while the
// camera turns. The game's camera on the train goes round the train (or Link) and keeps it in its place in the picture,
// and the train goes on along the rails meanwhile: of the draws placed with the camera (in the world: not what the game
// draws in the view itself, which stays on the screen whatever the camera does), on screen in both scenes, those that
// moved least on screen (within a pixel or a tenth of the least move), the nearest of them: the 3x3 part's rounding
// (half a 1/4096 step) puts the eye off by that times the pivot's distance, and what is near shows it most (turning
// slowly, the distance moves less than a pixel too). Its place in each view: va, vb. With none, straight ahead at pivot_depth (what is in the middle of the picture). (Before, always
// that: with the camera low, the train is low in the picture and the middle shows only the distance; turned about a
// point 100 units away while it went round the train 1 unit away, the blended camera's eye was off along the view by
// the distance times (1 - cos) of half the turn: the train, near, was drawn bigger or smaller in every blended frame,
// 3 to 8 pixels to and fro (the forest realm, the view low and towards the south-west).)
void camera_pivot(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<size_t>& to_a, Vec3& va,
                  Vec3& vb) {
    va = vb = {0, 0, pivot_depth(b)};
    const size_t ca = camera_load(a), cb = camera_load(b);
    if (ca == SIZE_MAX || cb == SIZE_MAX || a[ca].op != b[cb].op) return;
    const size_t len = size_t(entry_count(b[cb].op));
    if (ca + len > a.size() || cb + len > b.size()) return;
    // Whether a draw's position matrix starts from (a copy of) the scene's camera.
    const auto placed = [&](const std::vector<Entry>& e, size_t cam, const Draw& d) {
        if (d.chain.empty()) return false;
        const size_t i = d.chain.front();
        if (e[i].op != e[cam].op || i + len > e.size()) return false;
        for (size_t k = 0; k < len; k++)
            if (e[i + k].param != e[cam + k].param) return false;
        return true;
    };
    const std::vector<Draw> da = draws(a), db = draws(b);
    std::vector<const Draw*> a_at(a.size(), nullptr);
    for (const Draw& d : da) a_at[d.index] = &d;
    struct Still {
        double moved;
        const Draw *a, *b;
    };
    std::vector<Still> still;
    const auto on_screen = [](const Draw& d) { return d.w > 0 && d.x >= 0 && d.x < 256 && d.y >= 0 && d.y < 192; };
    for (const Draw& d : db) {
        if (d.index >= to_a.size() || to_a[d.index] == SIZE_MAX || !a_at[to_a[d.index]]) continue;
        const Draw& o = *a_at[to_a[d.index]];
        if (!on_screen(d) || !on_screen(o) || !placed(b, cb, d) || !placed(a, ca, o)) continue;
        still.push_back({std::hypot(d.x - o.x, d.y - o.y), &o, &d});
    }
    if (still.empty()) return;
    double least = still.front().moved;
    for (const Still& s : still) least = std::min(least, s.moved);
    std::vector<const Still*> near;
    for (const Still& s : still)
        if (s.moved <= least + std::max(1.0, least / 10)) near.push_back(&s);
    const Still& p = **std::min_element(near.begin(), near.end(), [](const Still* x, const Still* y) {
        return std::abs(x->b->view[2]) < std::abs(y->b->view[2]);
    });
    va = p.a->view, vb = p.b->view;
}

}  // namespace

double middle_depth_of(const std::vector<Entry>& e) { return middle_depth(e); }

void apply_view(std::vector<Entry>& e, const double rot[3][3], const double move[3]) {
    const auto fx = [](double v) { return uint32_t(int32_t(std::clamp(std::round(v * 4096.0), -2147483648.0, 2147483647.0))); };
    // The camera as the game loads it, to know its copies.
    const size_t cam = camera_load(e);
    std::vector<uint32_t> camera;
    if (cam != SIZE_MAX && cam + size_t(entry_count(e[cam].op)) <= e.size())
        for (size_t k = 0; k < size_t(entry_count(e[cam].op)); k++) camera.push_back(e[cam + k].param);
    const auto is_camera = [&](size_t i) {
        if (camera.empty() || e[i].op != e[cam].op || i + camera.size() > e.size()) return false;
        for (size_t k = 0; k < camera.size(); k++)
            if (e[i + k].param != camera[k]) return false;
        return true;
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
        // The camera's 3x3 part is rounded, and its translation made up for that at its eye: the rounding (half a
        // 1/4096 step) times the eye's distance from the world's origin, hundreds of units on the train, put the view a
        // tenth of a unit off, another way every frame. (Not the other whole loads: what they draw is near their own
        // origin, in a model's units.)
        Affine am;
        am.r = {{{m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}}};
        am.t = {m[3][0], m[3][1], m[3][2]};
        Affine origin;
        if (is_camera(i) && m[0][3] == 0 && m[1][3] == 0 && m[2][3] == 0 && m[3][3] == 1 && inverse(am, origin))
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++) out[3][c] -= origin.t[size_t(r)] * (int32_t(fx(out[r][c])) / 4096.0 - out[r][c]);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) e[i + size_t(r * cols + c)].param = fx(out[r][c]);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Which chunks are the same object (chunk_pairs)

std::vector<std::pair<size_t, size_t>> chunk_pairs(const std::vector<Entry>& a, const std::vector<Entry>& b,
                                                   const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                   size_t* found, size_t* placed) {
    const std::vector<std::pair<size_t, size_t>> order = matched_chunks(ca, cb);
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
                    l ^= op == 0x29 ? e[i].param & 0xFFFF : e[i].param, l *= 1099511628211ull;
                }
            }
            out[k].model = h, out[k].look = l;
        }
        const size_t cam = camera_load(e);
        Affine cm, ci;
        if (cam == SIZE_MAX || cam + size_t(entry_count(e[cam].op)) > e.size() || !read_affine(e, cam, cm) || !inverse(cm, ci))
            return out;
        for (const Draw& d : draws(e)) {
            const auto it = std::upper_bound(c.begin(), c.end(), d.index, [](size_t i, const Chunk& x) { return i < x.first; });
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
        return c.entries && c.first + c.entries <= e.size() && e[c.first + c.entries - 1].op == 0x50 ? c.entries - 1 : c.entries;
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
            if (ca[i].shape != cb[j].shape || size_of(a, ca[i]) != size_of(b, cb[j]) || ia[i].model != ib[j].model) continue;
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
    // scene. A row of statues: only the
    // first of the row loads the camera (11 entries more than the others, which pop it), so when the first goes off
    // screen the next one takes its size and could not be found by place; by order it paired with the one gone, at
    // another place and turned another way, and turned between the two for a frame.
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
// What moves (the depth of field's focus)

namespace {

// A chunk as seen: where it stands in the world (its first draw's origin, the camera taken out), the middle of its draws
// in front of the eye on the picture (0-1, y down) and their depth (units ahead), and whether all of them are solid
// (opaque, not shadows: smoke and steam drift, they are not what the camera follows).
struct Spot {
    bool placed = false, seen = false, solid = true;
    std::array<double, 3> at{};
    double u = 0, v = 0, depth = 0;
};

std::vector<Spot> spots(const std::vector<Entry>& e, const std::vector<Chunk>& c) {
    std::vector<Spot> out(c.size());
    const size_t cam = camera_load(e);
    Affine cm, ci;
    const bool world = cam != SIZE_MAX && cam + size_t(entry_count(e[cam].op)) <= e.size() && read_affine(e, cam, cm) &&
                       inverse(cm, ci);
    std::vector<int> n(c.size(), 0);
    for (const Draw& d : draws(e)) {
        const auto it = std::upper_bound(c.begin(), c.end(), d.index, [](size_t i, const Chunk& x) { return i < x.first; });
        if (it == c.begin()) continue;
        const size_t k = size_t(it - c.begin()) - 1;
        Spot& s = out[k];
        if (world && !s.placed) {
            std::array<double, 3> w = vec_mul({d.pos[3][0], d.pos[3][1], d.pos[3][2]}, ci.r);
            for (int j = 0; j < 3; j++) w[size_t(j)] += ci.t[size_t(j)];
            s.at = w, s.placed = true;
        }
        // (Not solid: a translucent polygon, a shadow, or a texture with translucent texels, A3I5 or A5I3: smoke,
        // steam, sparkles, often drawn at full alpha with such a texture. Not what the focus follows.)
        const uint32_t format = (d.tex >> 26) & 7;
        if (d.ortho || ((d.attr >> 16) & 31) != 31 || ((d.attr >> 4) & 3) == 3 || format == 1 || format == 6) s.solid = false;
        if (d.w <= 0) continue;
        s.u += d.x / 256.0, s.v += d.y / 192.0, s.depth += -d.view[2], ++n[k];
    }
    for (size_t k = 0; k < c.size(); k++)
        if (n[k]) out[k].seen = true, out[k].u /= n[k], out[k].v /= n[k], out[k].depth /= n[k];
    return out;
}

}  // namespace

bool moving_focus(const std::vector<Entry>& a, const std::vector<Entry>& b, double held_u, double held_v, double& u,
                  double& v, std::string* why, std::vector<FocusSpot>* spots_out, double mid_u, double mid_v,
                  double* score_out, FocusPick* still) {
    if (still) *still = {};
    if (spots_out) spots_out->clear();
    const std::vector<Chunk> ca = chunks(a), cb = chunks(b);
    const std::vector<Spot> sa = spots(a, ca), sb = spots(b, cb);
    const auto pairs = chunk_pairs(a, b, ca, cb);
    // What most of the scene does (the median move): the camera's own, where the camera load does not carry all of it
    // (a camera that follows the train, placed by another matrix). What moves is what does otherwise.
    std::array<double, 3> common{};
    {
        std::array<std::vector<double>, 3> d;
        for (const auto& [i, j] : pairs)
            if (sa[i].placed && sb[j].placed)
                for (size_t k = 0; k < 3; k++) d[k].push_back(sb[j].at[k] - sa[i].at[k]);
        if (d[0].empty()) return false;
        for (size_t k = 0; k < 3; k++) {
            std::nth_element(d[k].begin(), d[k].begin() + long(d[k].size() / 2), d[k].end());
            common[k] = d[k][d[k].size() / 2];
        }
    }
    // How far the scenery slides across the picture (the median screen move): a camera that follows a subject (the
    // opening's train: the world goes by, the train, Link and Zelda stay put in the picture). What then stays in its
    // place in the picture is what the camera follows, a subject as much as what moves on its own.
    double slide = 0;
    {
        std::vector<double> m;
        for (const auto& [i, j] : pairs)
            if (sa[i].seen && sb[j].seen) m.push_back(std::hypot((sb[j].u - sa[i].u) * 1.5, sb[j].v - sa[i].v));
        if (!m.empty()) {
            std::nth_element(m.begin(), m.begin() + long(m.size() / 2), m.end());
            slide = m[m.size() / 2];
        }
    }
    double best = 1e9;
    size_t chosen = SIZE_MAX;
    for (const auto& [i, j] : pairs) {
        const Spot &x = sa[i], &y = sb[j];
        if (spots_out && y.seen && y.u >= 0 && y.u <= 1 && y.v >= 0 && y.v <= 1)
            spots_out->push_back({float(y.u), float(y.v), 0});
        if (!x.placed || !y.placed || !y.seen || !y.solid || y.depth < 1) continue;
        if (y.u < 0.05 || y.u > 0.95 || y.v < 0.08 || y.v > 0.92) continue;
        // (The same edges on the picture shown: a screen's half of a joined view is half of it, mid_v 0 or 1.)
        const double shown_v = mid_v == 0.5 ? y.v : 0.5 - mid_v / 2 + y.v / 2;
        if (shown_v < 0.08 || shown_v > 0.88) continue;
        if (still) {
            double sc = std::hypot((y.u - mid_u) * 1.5, y.v - mid_v);
            if (std::hypot((y.u - held_u) * 1.5, y.v - held_v) < 0.08) sc -= 0.1;
            if (!still->on || sc < still->score) *still = {true, y.u, y.v, sc};
        }
        double moved = 0;
        for (size_t k = 0; k < 3; k++) moved = std::max(moved, std::abs(y.at[k] - x.at[k] - common[k]));
        // Followed: the scenery slid by more than 1% of the picture, this one by under a fifth of that, and kept its
        // distance (within 5%).
        const bool followed = x.seen && slide > 0.01 &&
                              std::hypot((y.u - x.u) * 1.5, y.v - x.v) < slide * 0.2 &&
                              std::abs(y.depth - x.depth) < 0.05 * y.depth;
        // (Moved across the view: a fraction of its distance. Not by half a unit or more: another object.)
        if (!followed && (moved / y.depth < 0.002 || moved >= 0.5)) continue;
        double score = std::hypot((y.u - mid_u) * 1.5, y.v - mid_v);
        if (followed) score -= 0.15;  // (the subject: before what flies by, smoke puffs and sparkles)
        if (std::hypot((y.u - held_u) * 1.5, y.v - held_v) < 0.08) score -= 0.1;  // (what it followed: keep it)
        if (why) {
            char line[160];
            std::snprintf(line, sizeof line, "  chunk %zu at %.2f,%.2f depth %.1f moved %.3f score %.2f\n", j, y.u, y.v,
                          y.depth, moved, score);
            *why += line;
        }
        if (spots_out && !spots_out->empty()) spots_out->back().kind = 1;
        if (score < best) best = score, u = y.u, v = y.v, chosen = spots_out ? spots_out->size() - 1 : SIZE_MAX;
    }
    if (spots_out && chosen < spots_out->size()) (*spots_out)[chosen].kind = 2;
    if (score_out) *score_out = best;
    return best < 1e9;
}

// ---------------------------------------------------------------------------------------------------------------
// Cameras (transitions between shots)

namespace {

Mat3 to_mat3(const double m[3][3]) {
    Mat3 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[size_t(i)][size_t(j)] = m[i][j];
    return r;
}

}  // namespace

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
    const std::array<double, 3> ea = vec_mul({-a.t[0], -a.t[1], -a.t[2]}, ia), eb = vec_mul({-b.t[0], -b.t[1], -b.t[2]}, ib);
    const std::array<double, 3> fa = vec_mul({0, 0, 1}, ia), fb = vec_mul({0, 0, 1}, ib);
    std::array<double, 3> p;
    for (size_t k = 0; k < 3; k++) {
        const double pa = ea[k] + depth_a * fa[k], pb = eb[k] + depth_b * fb[k];
        p[k] = pa + (pb - pa) * s;
    }
    const double depth = depth_a + (depth_b - depth_a) * s;
    // The rotation along the shortest arc, the rest (scale) linearly.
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
    const double len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= len;
    const Mat3 sa = mul(ra, transpose(qa)), sb = mul(rb, transpose(qb));
    Mat3 st{};
    for (size_t i = 0; i < 3; i++)
        for (size_t j = 0; j < 3; j++) st[i][j] = sa[i][j] + (sb[i][j] - sa[i][j]) * s;
    const Mat3 r = mul(st, from_quat(q));
    // The point looked at drawn straight ahead at its depth: p r + t = (0, 0, depth).
    const std::array<double, 3> pr = vec_mul(p, r);
    Camera c;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) c.r[i][j] = r[size_t(i)][size_t(j)];
    c.t[0] = -pr[0], c.t[1] = -pr[1], c.t[2] = depth - pr[2];
    return c;
}

namespace {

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

}  // namespace

bool camera_look_fits(const Camera& a, double depth_a, const Camera& b, double depth_b) {
    std::array<double, 3> ea, ta, eb, tb;
    if (!eye_and_target(a, depth_a, ea, ta) || !eye_and_target(b, depth_b, eb, tb)) return false;
    const double near = std::min(std::fabs(depth_a), std::fabs(depth_b));
    if (near < 2) return false;
    // The point looked at must stay well ahead of the eye all along (a turn about the same spot brings it through it).
    for (int i = 0; i <= 32; i++) {
        const double s = i / 32.0;
        std::array<double, 3> d;
        for (size_t k = 0; k < 3; k++) d[k] = (tb[k] - eb[k]) * s + (ta[k] - ea[k]) * (1 - s);
        if (length(d) < 0.5 * near) return false;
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
    Mat3 look{};
    for (size_t k = 0; k < 3; k++) look[k][0] = x[k], look[k][1] = y[k], look[k][2] = z[k];
    // The rest (scale) of each camera's matrix in straight lines, as camera_between does.
    const Mat3 sa = mul(ra, transpose(qa)), sb = mul(rb, transpose(qb));
    Mat3 st{};
    for (size_t i = 0; i < 3; i++)
        for (size_t j = 0; j < 3; j++) st[i][j] = sa[i][j] + (sb[i][j] - sa[i][j]) * s;
    const Mat3 r = mul(st, look);
    const std::array<double, 3> er = vec_mul(eye, r);
    Camera c;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) c.r[i][j] = r[size_t(i)][size_t(j)];
    c.t[0] = -er[0], c.t[1] = -er[1], c.t[2] = -er[2];
    return c;
}

bool camera_change(const Camera& a, const Camera& b, double& turn, double& moved) {
    const Mat3 ra = to_mat3(a.r), rb = to_mat3(b.r);
    Mat3 ia, ib, qa, qb;
    if (!invert(ra, ia) || !invert(rb, ib) || !rotation_of(ra, qa) || !rotation_of(rb, qb)) return false;
    const Quat pa = to_quat(qa), pb = to_quat(qb);
    const double dot = std::fabs(pa[0] * pb[0] + pa[1] * pb[1] + pa[2] * pb[2] + pa[3] * pb[3]);
    turn = 2 * std::acos(std::min(1.0, dot)) * 180 / 3.14159265358979323846;
    const std::array<double, 3> ea = vec_mul({-a.t[0], -a.t[1], -a.t[2]}, ia), eb = vec_mul({-b.t[0], -b.t[1], -b.t[2]}, ib);
    moved = std::sqrt((ea[0] - eb[0]) * (ea[0] - eb[0]) + (ea[1] - eb[1]) * (ea[1] - eb[1]) + (ea[2] - eb[2]) * (ea[2] - eb[2]));
    return true;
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
    // p game rot + move = p want: rot = game.r^-1 want.r, move = want.t - game.t rot.
    const Mat3 r = mul(gi, to_mat3(want.r));
    const std::array<double, 3> gt = vec_mul({game.t[0], game.t[1], game.t[2]}, r);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) rot[i][j] = r[size_t(i)][size_t(j)];
        move[i] = want.t[i] - gt[size_t(i)];
    }
}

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
