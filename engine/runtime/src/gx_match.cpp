#include "gx_match.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace ntr::gx {

int param_count(uint8_t op) {
    switch (op) {
    case 0x10: case 0x12: case 0x13: case 0x14: return 1;
    case 0x11: case 0x15: return 0;
    case 0x16: case 0x18: return 16;
    case 0x17: case 0x19: return 12;
    case 0x1A: return 9;
    case 0x1B: case 0x1C: return 3;
    case 0x20: case 0x21: case 0x22: return 1;
    case 0x23: return 2;
    case 0x24: case 0x25: case 0x26: case 0x27: case 0x28: case 0x29: case 0x2A: case 0x2B: return 1;
    case 0x30: case 0x31: case 0x32: case 0x33: return 1;
    case 0x34: return 32;
    case 0x40: return 1;
    case 0x41: return 0;
    case 0x50: case 0x60: return 1;
    case 0x70: return 3;
    case 0x71: return 2;
    case 0x72: return 1;
    default: return 0;
    }
}

namespace {

// Commands that do not tell what an object is, left out of chunk keys: the matrix stack, the lights (set once, after
// the camera), the material colours and shininess (set once for a run of objects, so only the first carries them: blob
// shadows), and the viewport (after the last object).
bool keyless(uint8_t op) { return (op >= 0x11 && op <= 0x14) || (op >= 0x30 && op <= 0x34) || op == 0x60; }

}  // namespace

std::vector<Chunk> chunks(const std::vector<Entry>& e) {
    std::vector<Chunk> out;
    uint8_t prev_op = 0;
    uint64_t h = 0, h_drawn = 0;  // the key so far, and as it was at the chunk's last END_VTXS
    bool drawn = false;
    for (size_t i = 0; i < e.size();) {
        const uint8_t op = e[i].op;
        const size_t n = std::min<size_t>(entry_count(op), e.size() - i);
        // Split after store/push/identity (0x13/0x11/0x15) so camera setup stays separate from the first object and
        // trailing matrix cleanup after an object doesn't leak into the next object's key. Keep SWAP_BUFFERS (0x50)
        // in its own chunk so the last object keeps the same key as earlier instances and halfway switching sees it.
        const bool starts = op == 0x10 || op == 0x12 || op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17;
        if (out.empty() || op == 0x50 ||
            (starts && (!is_matrix_op(prev_op) || prev_op == 0x13 || prev_op == 0x11 || prev_op == 0x15))) {
            out.push_back({0, i, 0});
            h = 1469598103934665603ull;
            drawn = false;
        }
        const auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        if (!keyless(op)) mix(op);
        if (op == 0x10) mix(e[i].param);
        // The texture's size and format, not its address (animated textures swap the address, and the palette).
        if (op == 0x2A) mix(e[i].param >> 16);
        if (op == 0x29) mix(e[i].param & 0xFFFF);  // without the alpha and polygon ID
        // What comes after a chunk's last vertex list sets up the next object (its polygon attributes, say: particles
        // set them before their matrix), so it is left out of the key: the last of a run would differ otherwise.
        if (op == 0x41) h_drawn = h, drawn = true;
        out.back().key = drawn ? h_drawn : h;
        out.back().entries += n;
        prev_op = op;
        i += n;
    }
    return out;
}

std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<std::pair<size_t, size_t>> out;
    if (n == 0 || m == 0 || n * m > 16'000'000) return out;
    std::vector<uint32_t> dp((n + 1) * (m + 1), 0);  // dp[i][j]: entries matched in a[i..], b[j..]
    const auto at = [&](size_t i, size_t j) -> uint32_t& { return dp[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            at(i, j) = a[i].key == b[j].key ? at(i + 1, j + 1) + uint32_t(b[j].entries)
                                            : std::max(at(i + 1, j), at(i, j + 1));
    for (size_t i = 0, j = 0; i < n && j < m;) {
        if (a[i].key == b[j].key && at(i, j) == at(i + 1, j + 1) + b[j].entries) {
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

// ---- Position-based pairing and camera-following ----

// The matrix mode each command runs in.
std::vector<uint8_t> matrix_modes(const std::vector<Entry>& e) {
    std::vector<uint8_t> mode(e.size(), 0);
    for (size_t i = 0, m = 0; i < e.size(); i += entry_count(e[i].op)) {
        if (e[i].op == 0x10) m = e[i].param & 3;
        mode[i] = uint8_t(m);
    }
    return mode;
}

// Where a chunk's object is: the object whose matrix is current when the chunk draws (at its first vertex; at its
// end, for a chunk that draws nothing). It tells apart the instances of one model, which share a chunk key and come in
// the stream in an order that shifts as objects enter and leave the view.
struct Anchor {
    bool ok = false, view = false;
    int64_t t[3] = {0, 0, 0};
    int32_t r[9] = {};  // the 3x3 part of the matrix that places it (none: zero), which tells apart those in one place
};

std::vector<Anchor> anchors_of(const std::vector<Entry>& e, const std::vector<uint8_t>& mode,
                               const std::vector<Chunk>& cs, size_t cam) {
    enum Base : uint8_t { kCamera, kIdentity, kObject };  // what the current object matrix stands on
    struct Current {
        Base base = kCamera;
        Anchor anchor;
    };
    Current cur;
    std::vector<Current> stack;
    std::array<Current, 32> slots{};
    std::vector<Anchor> out(cs.size());
    for (size_t c = 0; c < cs.size(); c++) {
        const size_t end = std::min(cs[c].first + cs[c].entries, e.size());
        bool drawn = false;
        for (size_t i = cs[c].first; i < end; i += entry_count(e[i].op)) {
            const uint8_t op = e[i].op;
            if (!drawn && (op == 0x40 || is_vertex_op(op))) {
                drawn = true;
                if (cur.base == kObject) out[c] = cur.anchor;
            }
            if (mode[i] != 1 && mode[i] != 2) continue;
            switch (op) {
            case 0x11:  // push
                if (stack.size() < 64) stack.push_back(cur);
                break;
            case 0x12: {  // pop n (a 6-bit signed count)
                const int n = int(e[i].param & 0x3F) - ((e[i].param & 0x20) ? 64 : 0);
                for (int k = 0; k < n && !stack.empty(); k++) cur = stack.back(), stack.pop_back();
                break;
            }
            case 0x13: slots[e[i].param & 31] = cur; break;
            case 0x14: cur = slots[e[i].param & 31]; break;
            case 0x15: cur = {kIdentity, {}}; break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1C: {
                const bool load = op == 0x16 || op == 0x17;
                const size_t k = op == 0x1C ? 0 : (op == 0x16 || op == 0x18) ? 12 : 9;
                if (i + k + 3 > e.size()) break;
                if (load && i == cam) {
                    cur = {kCamera, {}};
                    break;
                }
                if (!load && cur.base == kObject) break;  // (a node or part of the same object)
                Anchor a;
                a.ok = true;
                a.view = load || cur.base == kIdentity;
                for (size_t d = 0; d < 3; d++) a.t[d] = int32_t(e[i + k + d].param);
                if (int rows[3]; linear_rows(op, rows))
                    for (int r = 0; r < 3; r++)
                        for (int col = 0; col < 3; col++) a.r[r * 3 + col] = int32_t(e[i + size_t(rows[r] + col)].param);
                cur = {kObject, a};
                break;
            }
            default: break;
            }
        }
        if (!drawn && cur.base == kObject) out[c] = cur.anchor;
        // A chunk with no object matrix to blend needs no partner (a skinned mesh drawn vertex by vertex, each restoring
        // its bone, or a texture-matrix setup chunk before the next object).
        bool matrices = false;
        for (size_t i = cs[c].first; i < end && !matrices; i += entry_count(e[i].op))
            matrices = is_matrix_param_op(e[i].op) && (mode[i] == 1 || mode[i] == 2);
        if (!matrices) out[c] = {};
    }
    return out;
}

// A scene's camera, to bring view-space anchors to the world: v_view = v_world C + T (row vectors), so
// v_world = (v_view - T) C^-1.
struct CameraFrame {
    bool ok = false;
    double inv[3][3] = {};
    int64_t t[3] = {0, 0, 0};
};

CameraFrame camera_frame(const std::vector<Entry>& e, size_t cam) {
    CameraFrame f;
    int rows[3];
    if (cam == SIZE_MAX || !linear_rows(e[cam].op, rows) || cam + size_t(entry_count(e[cam].op)) > e.size()) return f;
    Mat3 m;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) m[r][k] = int32_t(e[cam + size_t(rows[r] + k)].param) / 4096.0;
    const double d = det(m);
    if (std::abs(d) < 1e-9) return f;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {  // the inverse: the cofactor matrix transposed over the determinant
            const int j1 = (j + 1) % 3, j2 = (j + 2) % 3, i1 = (i + 1) % 3, i2 = (i + 2) % 3;
            f.inv[i][j] = (m[j1][i1] * m[j2][i2] - m[j1][i2] * m[j2][i1]) / d;
        }
    const size_t tk = e[cam].op == 0x16 ? 12 : 9;
    for (size_t k = 0; k < 3; k++) f.t[k] = int32_t(e[cam + tk + k].param);
    f.ok = true;
    return f;
}

void to_world(Anchor& a, const CameraFrame& f) {
    if (!a.ok || !a.view || !f.ok) return;
    double w[3] = {0, 0, 0};
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) w[c] += double(a.t[r] - f.t[r]) * f.inv[r][c];
    for (int c = 0; c < 3; c++) a.t[c] = std::llround(std::clamp(w[c], -1e15, 1e15));  // (a camera nearly flat)
}

constexpr int64_t kTwinNear = 0x1000;
constexpr int64_t kTurnMax = 0x400;
constexpr size_t kTwinPairsMax = 1'000'000;
constexpr int64_t kTwinFar = 0x8000;

std::vector<std::pair<size_t, size_t>> pair_chunks(const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                   const std::vector<Anchor>& aa, const std::vector<Anchor>& ab,
                                                   size_t& reordered) {
    struct Group {
        std::vector<size_t> a, b;
    };
    std::unordered_map<uint64_t, Group> groups;
    for (size_t i = 0; i < ca.size(); i++)
        if (aa[i].ok) groups[ca[i].key].a.push_back(i);
    for (size_t j = 0; j < cb.size(); j++)
        if (ab[j].ok) groups[cb[j].key].b.push_back(j);
    const auto by_place = [&](uint64_t key) {
        const auto it = groups.find(key);
        return it != groups.end() && it->second.a.size() * it->second.b.size() <= kTwinPairsMax;
    };
    std::vector<std::pair<size_t, size_t>> out;
    std::vector<size_t> by_order(cb.size(), SIZE_MAX), partner(cb.size(), SIZE_MAX);
    std::vector<uint8_t> used(ca.size(), 0);
    std::vector<std::pair<size_t, size_t>> mixed;
    for (const auto& [i, j] : align(ca, cb)) {
        by_order[j] = i;
        if (aa[i].ok != ab[j].ok) {
            mixed.push_back({i, j});
            continue;
        }
        if (aa[i].ok && by_place(cb[j].key)) continue;
        out.push_back({i, j});
        partner[j] = i;
        used[i] = 1;
    }
    constexpr int64_t kNone = INT64_MAX;
    struct Nearest {
        size_t at = SIZE_MAX, order = SIZE_MAX;
        int64_t d1 = kNone, d2 = kNone;
    };
    const auto offer = [](Nearest& n, size_t at, int64_t d, size_t order) {
        if (d < n.d1 || (d == n.d1 && order < n.order)) {
            n.d2 = n.d1;
            n.d1 = d, n.at = at, n.order = order;
        } else if (d < n.d2) {
            n.d2 = d;
        }
    };
    const auto clear = [](const Nearest& n) { return n.d2 == kNone || n.d1 < std::max(kTwinNear, n.d2 / 2); };
    const auto pair_group = [&](const Group& g, int64_t within) {
        std::vector<Nearest> for_a(g.a.size()), for_b(g.b.size());
        for (size_t x = 0; x < g.a.size(); x++)
            for (size_t y = 0; y < g.b.size(); y++) {
                const Anchor &p = aa[g.a[x]], &q = ab[g.b[y]];
                int64_t turn = 0;
                for (int k = 0; k < 9; k++) turn += std::llabs(int64_t(q.r[k]) - p.r[k]);
                const int64_t d = std::llabs(q.t[0] - p.t[0]) + std::llabs(q.t[1] - p.t[1]) +
                                  std::llabs(q.t[2] - p.t[2]) + std::min(turn, kTurnMax);
                const size_t order = x > y ? x - y : y - x;
                offer(for_a[x], y, d, order);
                offer(for_b[y], x, d, order);
            }
        for (size_t y = 0; y < g.b.size(); y++) {
            const size_t x = for_b[y].at;
            if (x == SIZE_MAX || for_a[x].at != y || !clear(for_b[y]) || !clear(for_a[x]) || for_b[y].d1 > within)
                continue;
            out.push_back({g.a[x], g.b[y]});
            partner[g.b[y]] = g.a[x];
            used[g.a[x]] = 1;
        }
    };
    for (const auto& [key, g] : groups)
        if (!g.a.empty() && !g.b.empty() && by_place(key)) pair_group(g, kTwinFar);
    for (const auto& [i, j] : mixed)
        if (!used[i] && partner[j] == SIZE_MAX) {
            out.push_back({i, j});
            partner[j] = i;
            used[i] = 1;
        }
    for (size_t j = 0; j < cb.size(); j++)
        reordered += ab[j].ok && partner[j] != SIZE_MAX && partner[j] != by_order[j];
    return out;
}

// View-space objects (particles, billboards) whose partner was not found get the blended camera too: M C_b^-1 C_out.
void follow_camera(const std::vector<Entry>& b, const std::vector<uint8_t>& mode, size_t cam,
                   const std::vector<uint8_t>& left, std::vector<Entry>& out) {
    const CameraFrame from = camera_frame(b, cam);
    int rows[3];
    if (!from.ok || !linear_rows(b[cam].op, rows)) return;
    const size_t n = size_t(entry_count(b[cam].op)), tk = b[cam].op == 0x16 ? 12 : 9;
    bool same = true;
    for (size_t k = 0; k < n; k++) same &= out[cam + k].param == b[cam + k].param;
    if (same) return;
    Mat3 to;
    double to_t[3];
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) to[r][k] = int32_t(out[cam + size_t(rows[r] + k)].param) / 4096.0;
    for (size_t k = 0; k < 3; k++) to_t[k] = int32_t(out[cam + tk + k].param);
    Mat3 turn{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) turn[i][j] += from.inv[i][k] * to[k][j];
    enum Base : uint8_t { kCamera, kIdentity, kObject };
    Base cur = kCamera;
    std::vector<Base> stack;
    std::array<Base, 32> slots{};
    bool depth = true, stored_depth = true;
    std::vector<uint8_t> depths;
    const auto put = [&](size_t i, double v) {
        out[i].param = uint32_t(int32_t(std::clamp(std::round(v), -2147483648.0, 2147483647.0)));
    };
    for (size_t i = 0; i < b.size(); i += size_t(entry_count(b[i].op))) {
        const uint8_t op = b[i].op;
        if (mode[i] == 0) {
            if (op == 0x16 && i + 16 <= b.size()) depth = b[i + 11].param != 0;
            else if (op == 0x15) depth = false;
            else if (op == 0x11) depths.push_back(depth);
            else if (op == 0x12 && !depths.empty()) depth = depths.back() != 0, depths.pop_back();
            else if (op == 0x13) stored_depth = depth;
            else if (op == 0x14) depth = stored_depth;
            continue;
        }
        if (mode[i] != 1 && mode[i] != 2) continue;
        switch (op) {
        case 0x11:
            if (stack.size() < 64) stack.push_back(cur);
            break;
        case 0x12: {
            const int m = int(b[i].param & 0x3F) - ((b[i].param & 0x20) ? 64 : 0);
            for (int k = 0; k < m && !stack.empty(); k++) cur = stack.back(), stack.pop_back();
            break;
        }
        case 0x13: slots[b[i].param & 31] = cur; break;
        case 0x14: cur = slots[b[i].param & 31]; break;
        case 0x15: cur = kIdentity; break;
        case 0x16: case 0x17: case 0x18: case 0x19: case 0x1C: {
            const bool load = op == 0x16 || op == 0x17;
            const size_t k = op == 0x1C ? 0 : (op == 0x16 || op == 0x18) ? 12 : 9;
            if (i + size_t(entry_count(op)) > b.size()) break;
            if (load && i == cam) {
                cur = kCamera;
                break;
            }
            const bool view = load || cur == kIdentity;
            if (!(!load && cur == kObject)) cur = kObject;
            if (!view || !depth || !left[i]) break;
            double v[3];
            for (size_t d = 0; d < 3; d++) v[d] = double(int32_t(b[i + k + d].param)) - double(from.t[d]);
            for (size_t d = 0; d < 3; d++)
                put(i + k + d, v[0] * turn[0][d] + v[1] * turn[1][d] + v[2] * turn[2][d] + to_t[d]);
            int r3[3];
            if (linear_rows(op, r3)) {
                Mat3 m;
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) m[r][c] = int32_t(b[i + size_t(r3[r] + c)].param) / 4096.0;
                if (m[0][2] == 0 && m[1][2] == 0 && m[2][0] == 0 && m[2][1] == 0) break;  // (a billboard)
                const Mat3 t = mul(m, turn);
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) put(i + size_t(r3[r] + c), t[r][c] * 4096.0);
            }
            break;
        }
        default: break;
        }
    }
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

Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den) {
    // A camera cut: show the new scene as it is.
    size_t cam_a = camera_load(a), cam_b = camera_load(b);
    if (projection_jumped(a, b)) return {0, 0, true};
    const auto lerp = [&](uint32_t x, uint32_t y) {
        const int64_t from = int32_t(y), to = int32_t(x);  // from the new scene back towards the old one
        return uint32_t(int32_t(from + (to - from) * (den - num) / den));
    };
    const std::vector<Chunk> ca = chunks(a), cb = chunks(b);
    // If the first position-mode load draws vertices directly and shares its chunk key with another object in the same
    // scene (pre-multiplied view models with no separate camera setup), treat it as an object rather than the camera.
    const auto is_repeated_view_model = [&](const std::vector<Entry>& e, const std::vector<Chunk>& cs, size_t cam) {
        if (cam == SIZE_MAX) return false;
        for (const Chunk& c : cs) {
            if (cam < c.first || cam >= c.first + c.entries) continue;
            bool draws = false, keeps = false;
            for (size_t i = c.first; i < c.first + c.entries && i < e.size(); i += entry_count(e[i].op)) {
                draws |= e[i].op == 0x40;
                keeps |= e[i].op == 0x11 || e[i].op == 0x13;
            }
            if (!draws || keeps) return false;
            int copies = 0;
            for (const Chunk& x : cs)
                if (x.key == c.key && ++copies > 1) return true;
            return false;
        }
        return false;
    };
    if (is_repeated_view_model(a, ca, cam_a) || is_repeated_view_model(b, cb, cam_b)) cam_a = cam_b = SIZE_MAX;
    const bool cameras = cam_a != SIZE_MAX && cam_b != SIZE_MAX && b[cam_b].op == a[cam_a].op &&
                         cam_b + entry_count(b[cam_b].op) <= b.size() &&
                         cam_a + entry_count(a[cam_a].op) <= a.size();
    if (cameras && jumped(a, cam_a, b, cam_b)) {
        return {0, 0, true};
    }
    // The matrix mode each command runs in: object matrices are the ones in the position modes.
    const std::vector<uint8_t> mode_a = matrix_modes(a), mode = matrix_modes(b);
    // For texture coordinates: the texture (TEXIMAGE_PARAM) each command of `b` is drawn with, and the polygon (vertex
    // list, BEGIN_VTXS .. END_VTXS) it belongs to: texture coordinates set before a BEGIN_VTXS are for its list.
    std::vector<uint32_t> tex(b.size(), 0), list(b.size(), 0);
    size_t lists = 0;
    for (size_t i = 0, t = 0; i < b.size(); i += entry_count(b[i].op)) {
        if (b[i].op == 0x2A) t = b[i].param;
        if (b[i].op == 0x40) ++lists;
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
    std::vector<uint8_t> covered(b.size(), 0);  // the commands of `b` that lined up with one of `a`
    std::vector<uint8_t> left(b.size(), 1);     // those that were not blended with it (nor the same in both)
    // Blends a matrix command both scenes have (at a[ja] and b[jb]).
    const auto blend_command = [&](size_t ja, size_t jb) {
        const uint8_t op = b[jb].op;
        const size_t len = size_t(entry_count(op));
        if (!is_matrix_param_op(op) || a[ja].op != op || ja + len > a.size() || jb + len > b.size()) return;
        bool changed = false;
        for (size_t p = 0; p < len; p++) changed |= a[ja + p].param != b[jb + p].param;
        left[jb] = changed;
        if (!changed) return;
        // Object matrices turn along the shortest arc. The camera stays element-wise: like RT64, which found
        // cameras look better that way, and its jumps are what detects cuts.
        int rows[3];
        Linear linear = Linear::Unsupported;
        if ((mode[jb] == 1 || mode[jb] == 2) && jb != cam_b && linear_rows(op, rows)) {
            if (jumped(a, ja, out, jb, /*outside_3x3=*/true)) {
                ++snapped;
                return;
            }
            linear = blend_linear(a, ja, out, jb, double(num) / den);
            if (linear == Linear::Jumped) {
                ++snapped;
                return;
            }
        }
        if (linear == Linear::Unsupported && jumped(a, ja, out, jb)) {
            ++snapped;
            return;
        }
        left[jb] = 0;
        for (size_t p = 0; p < len; p++) {
            if (a[ja + p].param == b[jb + p].param) continue;
            ++blended;
            const auto in_row = [&](int r) { return p >= size_t(rows[r]) && p < size_t(rows[r]) + 3; };
            const bool in_3x3 = linear == Linear::Blended && (in_row(0) || in_row(1) || in_row(2));
            if (!in_3x3) out[jb + p].param = lerp(a[ja + p].param, b[jb + p].param);
        }
    };
    const auto drawn_end = [](const std::vector<Entry>& e, const Chunk& c) {
        const size_t end = std::min(c.first + c.entries, e.size());
        size_t last = end;
        for (size_t i = c.first; i < end; i += entry_count(e[i].op))
            if (e[i].op == 0x41) last = i + size_t(entry_count(e[i].op));
        return last;
    };
    const auto blend_chunks = [&](const Chunk& x, const Chunk& y, bool tail) {
        const bool match_tex = x.key == y.key;
        size_t ja = x.first, jb = y.first;
        const size_t ea = tail ? std::min(x.first + x.entries, a.size()) : drawn_end(a, x);
        const size_t eb = tail ? std::min(y.first + y.entries, b.size()) : drawn_end(b, y);
        for (;;) {
            while (ja < ea && !is_matrix_param_op(a[ja].op) && !(match_tex && a[ja].op == 0x22)) ja += entry_count(a[ja].op);
            while (jb < eb && !is_matrix_param_op(b[jb].op) && !(match_tex && b[jb].op == 0x22)) jb += entry_count(b[jb].op);
            if (ja >= ea || jb >= eb) break;
            if (a[ja].op != b[jb].op || mode_a[ja] != mode[jb]) break;
            if (a[ja].op == 0x22) {
                blended += blend_texcoord(ja, jb);
            } else {
                covered[jb] = 1;
                blend_command(ja, jb);
            }
            ja += entry_count(a[ja].op), jb += entry_count(b[jb].op);
        }
    };
    const CameraFrame fa = camera_frame(a, cam_a), fb = camera_frame(b, cam_b);
    std::vector<Anchor> aa = anchors_of(a, mode_a, ca, cam_a), ab = anchors_of(b, mode, cb, cam_b);
    for (Anchor& x : aa) to_world(x, fa);
    for (Anchor& x : ab) to_world(x, fb);
    size_t reordered = 0;
    std::vector<std::pair<size_t, size_t>> pairs = pair_chunks(ca, cb, aa, ab, reordered);
    if (same_opcodes(a, b) && ca.size() == cb.size()) {
        std::vector<uint8_t> used(ca.size(), 0), paired(cb.size(), 0);
        for (const auto& [i, j] : pairs) used[i] = 1, paired[j] = 1;
        for (size_t j = 0; j < cb.size(); j++)
            if (!paired[j] && !used[j] && !(aa[j].ok && ab[j].ok) && ca[j].first == cb[j].first &&
                ca[j].entries == cb[j].entries)
                pairs.push_back({j, j});
    }
    std::vector<size_t> partner_of(ca.size(), SIZE_MAX);
    for (const auto& [i, j] : pairs) partner_of[i] = j;
    for (const auto& [i, j] : pairs) {
        const bool tail = i + 1 < ca.size() && partner_of[i + 1] == j + 1;
        blend_chunks(ca[i], cb[j], tail);
    }
    if (cameras && !covered[cam_b]) {
        covered[cam_b] = 1;
        blend_command(cam_a, cam_b);
    }
    if (cameras) follow_camera(b, mode, cam_b, left, out);
    Blend result{blended, snapped, false};
    result.reordered = reordered;
    if (int64_t(num) * 2 < den) switch_halfway(a, b, ca, cb, align(ca, cb), out, result);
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
