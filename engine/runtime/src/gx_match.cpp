#include "gx_match.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <unordered_map>

namespace ntr::gx {

std::vector<Chunk> chunks(const std::vector<Entry>& e) {
    std::vector<Chunk> out;
    uint8_t prev_op = 0;
    uint32_t mode = 0;
    uint64_t h = 0;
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
            out.push_back({0, i, 0});
            h = 1469598103934665603ull;
            pose = Pose{};
        }
        const auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        mix(op);
        if (op == 0x10) {
            mode = e[i].param & 3;
            mix(e[i].param);
        } else if (op == 0x2A || op == 0x2B) {
            mix(e[i].param);
        } else if (op == 0x29) {
            mix(e[i].param & 0xFFFF);  // without the alpha and polygon ID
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
// projection_jumped).
size_t camera_load(const std::vector<Entry>& e) {
    uint32_t mode = 0;
    for (size_t i = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) mode = e[i].param & 3;
        if ((e[i].op == 0x16 || e[i].op == 0x17) && (mode == 1 || mode == 2)) return i;
    }
    return SIZE_MAX;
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

// The camera, blended element-wise (see blend): the matrix in out[ib], between a[ia] and what out[ib] holds of the new
// scene in b[ib], by fraction t from a. Its elements are rounded, and what it draws is far from the world's origin: in
// Phantom Hourglass's sea the ship is 1.25 units from the camera and 90 from the origin, so a rotation element off by
// half of 1/4096 moved the ship by most of a DS pixel, in the blended frames only (it wobbled as the camera turned).
// So, as the game builds it: the rotation rounded, and then the translation that puts the (exactly blended) eye at the
// view's origin, where the rounding moves nothing. False (element-wise then) when it is not a rotation and a
// translation.
bool blend_camera(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib, std::vector<Entry>& out,
                  double t) {
    int rows[3];
    const uint8_t op = b[ib].op;
    if ((op != 0x16 && op != 0x17) || !linear_rows(op, rows)) return false;
    const int at = op == 0x16 ? 12 : 9;  // the translation's first parameter
    const auto exact = [&](int p) {
        const double va = int32_t(a[ia + p].param), vb = int32_t(b[ib + p].param);
        return va + (vb - va) * t;
    };
    if (op == 0x16)
        for (const int p : {3, 7, 11, 15})
            if (a[ia + p].param != (p == 15 ? 0x1000u : 0u) || b[ib + p].param != (p == 15 ? 0x1000u : 0u)) return false;
    Mat3 m;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) m[r][k] = exact(rows[r] + k) / 4096.0;
    const double d = det(m);
    if (std::abs(d) < 1e-3) return false;
    // The eye: the world point e with e M + t = 0 (row vectors), so e = -t M^-1.
    std::array<double, 3> tr{exact(at), exact(at + 1), exact(at + 2)}, eye{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {  // M^-1[j][i] = cofactor[i][j] / d
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            eye[size_t(i)] -= tr[size_t(j)] * (m[i1][j1] * m[i2][j2] - m[i1][j2] * m[i2][j1]) / d;
        }
    const auto put = [&](int p, double v) {
        out[ib + p].param = uint32_t(int32_t(std::clamp(std::round(v), -2147483648.0, 2147483647.0)));
    };
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) put(rows[r] + k, m[r][k] * 4096.0);
    for (int k = 0; k < 3; k++) {
        double v = 0;
        for (int r = 0; r < 3; r++) v -= eye[size_t(r)] * double(int32_t(out[ib + rows[r] + k].param)) / 4096.0;
        put(at + k, v);
    }
    return true;
}

// Whether the camera jumped between a[ia] and b[ib]. Checking raw translation measures how far the world origin moved
// in view space (eye_distance * turn_angle): far from the origin (the train overworld, open sea), a small 1-2 degree
// turn exceeds kJumpTranslation and triggers a false cut. Check the 3x3 part (and 4x4 w column) plus how far a's eye
// moved as b sees it (identical to jumped() when the camera does not turn).
bool camera_jumped(const std::vector<Entry>& a, size_t ia, const std::vector<Entry>& b, size_t ib) {
    const uint8_t op = b[ib].op;
    int rows[3];
    if (a[ia].op != op || (op != 0x16 && op != 0x17) || !linear_rows(op, rows)) return jumped(a, ia, b, ib);
    if (op == 0x16) {
        for (const int p : {3, 7, 11, 15})
            if (a[ia + p].param != (p == 15 ? 0x1000u : 0u) || b[ib + p].param != (p == 15 ? 0x1000u : 0u))
                return jumped(a, ia, b, ib);
    }
    const int n = entry_count(op);
    const int at = op == 0x16 ? 12 : 9;
    for (int k = 0; k < n; k++) {
        const bool translation = k >= at && k < at + 3;
        if (!translation && std::abs(int64_t(int32_t(b[ib + k].param)) - int32_t(a[ia + k].param)) > kJumpLinear)
            return true;
    }
    Mat3 ma, mb;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            ma[r][k] = double(int32_t(a[ia + rows[r] + k].param)) / 4096.0;
            mb[r][k] = double(int32_t(b[ib + rows[r] + k].param)) / 4096.0;
        }
    const double d = det(ma);
    if (std::abs(d) < 1e-6) return jumped(a, ia, b, ib);
    // World eye of a: ea * ma + ta = 0  =>  ea = -ta * ma^-1.
    std::array<double, 3> ta, tb, ea{};
    for (int k = 0; k < 3; k++) {
        ta[size_t(k)] = double(int32_t(a[ia + at + k].param)) / 4096.0;
        tb[size_t(k)] = double(int32_t(b[ib + at + k].param)) / 4096.0;
    }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            ea[size_t(i)] -= ta[size_t(j)] * (ma[i1][j1] * ma[i2][j2] - ma[i1][j2] * ma[i2][j1]) / d;
        }
    for (int k = 0; k < 3; k++) {
        double eye_in_b = tb[size_t(k)];
        for (int r = 0; r < 3; r++) eye_in_b += ea[size_t(r)] * mb[r][k];
        if (std::abs(eye_in_b) > double(kJumpTranslation) / 4096.0) return true;
    }
    return false;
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

// See blend(): before half way, what the newer scene has alone is left out and what the older one had alone is drawn,
// gap by gap between the aligned chunks, where that can be done exactly; a gap where it cannot is left as it is (a
// newer thing whose older one cannot be drawn would vanish for half the time).
void switch_halfway(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Chunk>& ca,
                    const std::vector<Chunk>& cb, const std::vector<std::pair<size_t, size_t>>& pairs,
                    std::vector<Entry>& out, Blend& result) {
    // (Too little in common is another scene, not motion: as PH-PC-Recomp, at least half of the newer one.)
    size_t matched = 0;
    for (const auto& [i, j] : pairs) matched += cb[j].entries;
    if (pairs.empty() || matched * 2 < b.size()) return;
    std::vector<size_t> pair_of_a(ca.size(), SIZE_MAX);
    std::vector<bool> b_matched(cb.size(), false);
    for (const auto& [i, j] : pairs) pair_of_a[i] = j, b_matched[j] = true;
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
            bool whole = in0 && in1;
            for (size_t c = c0; whole && c <= c1; c++) whole = !b_matched[c];
            if (whole) gone.push_back(&l);
            else bad = true;  // (shared with an aligned chunk)
        }
        std::vector<size_t> back;  // the older scene's chunks to draw
        for (size_t i = ai0; i < ai1; i++)
            if (a_has_list[i]) back.push_back(i);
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

Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            Pairs* cached) {
    // A camera cut: show the new scene as it is.
    const size_t cam_a = camera_load(a), cam_b = camera_load(b);
    const bool cameras = cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
                         cam_b + entry_count(b[cam_b].op) <= b.size() && cam_a + entry_count(a[cam_a].op) <= a.size();
    if (cameras && camera_jumped(a, cam_a, b, cam_b)) {
        return {0, 0, true};
    }
    if (projection_jumped(a, b)) return {0, 0, true};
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
            if (!changed) continue;
            // Object matrices turn along the shortest arc. The camera stays element-wise: like RT64, which found
            // cameras look better that way, and its jumps are what detects cuts.
            int rows[3];
            Linear linear = Linear::Unsupported;
            if ((mode[jb] == 1 || mode[jb] == 2) && jb != cam_b && linear_rows(op, rows)) {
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
            if (jb == cam_b && cameras && blend_camera(a, ja, b, jb, out, double(num) / den)) {
                ++blended;
                continue;
            }
            for (size_t p = 0; p < len; p++) {
                if (a[ja + p].param == b[jb + p].param) continue;
                ++blended;
                const auto in_row = [&](int r) { return p >= size_t(rows[r]) && p < size_t(rows[r]) + 3; };
                const bool in_3x3 = linear == Linear::Blended && (in_row(0) || in_row(1) || in_row(2));
                if (!in_3x3) out[jb + p].param = lerp(a[ja + p].param, b[jb + p].param);
            }
        }
    };
    std::vector<Chunk> local_ca, local_cb;
    std::vector<std::pair<size_t, size_t>> local_pairs;
    if (cached) {
        if (cached->a != a.data() || cached->na != a.size() || cached->b != b.data() || cached->nb != b.size()) {
            if (cached->b == a.data() && cached->nb == a.size()) cached->ca = std::move(cached->cb);
            else cached->ca = chunks(a);
            cached->cb = chunks(b);
            cached->pairs = align(cached->ca, cached->cb);
            cached->a = a.data(), cached->na = a.size(), cached->b = b.data(), cached->nb = b.size();
        }
    } else {
        local_ca = chunks(a), local_cb = chunks(b);
        local_pairs = align(local_ca, local_cb);
    }
    const std::vector<Chunk>& ca = cached ? cached->ca : local_ca;
    const std::vector<Chunk>& cb = cached ? cached->cb : local_cb;
    const std::vector<std::pair<size_t, size_t>>& pairs = cached ? cached->pairs : local_pairs;
    bool cam_blended = false;
    for (const auto& [i, j] : pairs) {
        if (ca[i].entries != cb[j].entries) continue;
        blend_range(ca[i].first, cb[j].first, cb[j].entries);
        if (cam_b != SIZE_MAX && cam_b >= cb[j].first && cam_b < cb[j].first + cb[j].entries) cam_blended = true;
    }
    if (!cam_blended && cam_a != SIZE_MAX && cam_b != SIZE_MAX && a[cam_a].op == b[cam_b].op) {
        const size_t n = size_t(entry_count(b[cam_b].op));
        if (cam_a + n <= a.size() && cam_b + n <= b.size()) blend_range(cam_a, cam_b, n);
    }
    Blend result{blended, snapped, false};
    if (int64_t(num) * 2 < den) switch_halfway(a, b, ca, cb, pairs, out, result);
    return result;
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
