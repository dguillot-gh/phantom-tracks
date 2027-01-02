// The launcher's pictures from the player's ROM (launcher_art.hpp).
#include "launcher_art.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <thread>

#include "png.hpp"

#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__clang__) || defined(__GNUC__))
#define NTR_ART_AVX2 1
#ifdef _WIN32
#include <windows.h>
#endif
#endif

namespace waifu2x {  // res/waifu2x/upconv_7_scale2x.f16, embedded by cmake/EmbedFont.cmake
extern const unsigned char kNetData[];
extern const size_t kNetSize;
}  // namespace waifu2x

namespace fs = std::filesystem;

namespace ntr::launcher_art {
namespace {

// ---- Where the pictures are ----------------------------------------------------------------------------------------

constexpr int kPaintW = 256, kPaintH = 192, kLogoW = 256, kLogoH = 128;

constexpr Painting kPh[] = {
    {"Event/Kamishibai/kami1/kami1-06", .47f, .40f, 1.f, false},    // Link and Tetra on the pirate ship
    {"Event/Kamishibai/kami1/kami1-01", .50f, .40f, 1.f, false},    // the pirates
    {"Event/Kamishibai/kami3/kami3-07", .33f, .42f, 1.12f, true},   // Link's boat on the chart
};
constexpr Painting kSt[] = {
    {"Event/Kamishibai/ed/ED_02", .52f, .50f, 1.f, false},          // the train by the house that is being built
    {"Event/Kamishibai/ed/ED_05", .56f, .60f, 1.f, true},           // the train between the castle and the Tower
    {"Event/Kamishibai/ed/ED_11", .40f, .04f, 1.f, false},          // the train, Link and Zelda
    {"Event/Kamishibai/ed/ED_04", .64f, .15f, 1.f, true},           // Link and the children are shown a picture
    {"Event/Kamishibai/ed/ED_03", .68f, .04f, 1.f, true},           // Link at the shop's counter
};

struct LogoPlace {
    const char* file;
    size_t palette, picture;      // which of the archive's files
    int x0, y0, x1, y1;           // "THE LEGEND OF": dark red, without an edge of its own
};
constexpr LogoPlace kPhLogo{"English/Menu/Tex2D/title.bin", 0, 1, 80, 16, 174, 27};
constexpr LogoPlace kStLogo{"English/Screen/tex2d.bin", 3, 4, 88, 20, 175, 30};
const LogoPlace& logo_place(const std::string& game) { return game == "st" ? kStLogo : kPhLogo; }

// Single files out of a ROM on disk: only its file table is read, not the whole 64 or 128 MB.
class RomFile {
public:
    explicit RomFile(const fs::path& path) : in_(path, std::ios::binary) {
        std::vector<uint8_t> head = bytes(0, 0x200);
        if (head.size() != 0x200) return;
        auto at = [&](size_t o) { return uint32_t(head[o] | head[o + 1] << 8 | head[o + 2] << 16 | uint32_t(head[o + 3]) << 24); };
        auto put = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; i++) head[o + size_t(i)] = uint8_t(v >> (8 * i)); };
        const uint32_t names_size = at(0x44), table_size = at(0x4C);
        if (names_size > (4u << 20) || table_size > (1u << 20)) return;
        const std::vector<uint8_t> names = bytes(at(0x40), names_size), table = bytes(at(0x48), table_size);
        if (names.size() != names_size || table.size() != table_size) return;
        put(0x40, uint32_t(head.size()));
        head.insert(head.end(), names.begin(), names.end());
        put(0x48, uint32_t(head.size()));
        head.insert(head.end(), table.begin(), table.end());
        head_ = std::move(head);
    }
    std::vector<uint8_t> file(const std::string& path) {
        const auto [start, end] = rom_art::nds_range(head_, path);
        return end > start && end - start <= (8u << 20) ? bytes(start, end - start) : std::vector<uint8_t>{};
    }

private:
    std::vector<uint8_t> bytes(uint32_t at, uint32_t n) {
        std::vector<uint8_t> out(n);
        in_.clear();
        in_.seekg(std::streamoff(at));
        in_.read(reinterpret_cast<char*>(out.data()), std::streamsize(n));
        out.resize(size_t(std::max<std::streamsize>(in_.gcount(), 0)));
        return out;
    }
    std::ifstream in_;
    std::vector<uint8_t> head_;
};

// A plain 8 bit picture and its BGR555 colours. `clear`: colour 0 is see-through.
bool picture(std::span<const uint8_t> px, std::span<const uint8_t> colours, int w, int h, bool clear, RomPicture& out) {
    const size_t n = colours.size() / 2;
    if (px.size() < size_t(w) * size_t(h) || n < 2) return false;
    out = {};
    out.w = w, out.h = h;
    out.argb.resize(size_t(w) * size_t(h));
    for (size_t i = 0; i < out.argb.size(); i++) {
        if (clear && px[i] == 0) continue;
        const size_t c = (px[i] % n) * 2;
        const uint32_t v = uint32_t(colours[c] | colours[c + 1] << 8);
        out.argb[i] = 0xFF000000u | (v & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v >> 10 & 31) * 255 / 31;
    }
    return true;
}

// ---- waifu2x's upconv_7, twice the size ----------------------------------------------------------------------------
// Six 3x3 convolutions and one 4x4 transposed one, on small tiles: what is kept in memory is a few MB whatever the
// picture's size. Eight numbers at a time (the compiler makes SSE2 or NEON of them, or AVX2 where the PC has it).

constexpr int kPlanes[] = {3, 16, 32, 64, 128, 128, 256};
constexpr int kLayers = 6, kTile = 64, kHalo = 7;

typedef float Eight __attribute__((vector_size(32), aligned(4), may_alias));
#define NTR_ART_INLINE inline __attribute__((always_inline))

struct Planes {  // c pictures of w x h, each row with room for a whole Eight past its end
    int c = 0, w = 0, h = 0, stride = 0;
    std::vector<float> v;
    void size(int c_, int w_, int h_) {
        c = c_, w = w_, h = h_, stride = ((w_ + 7) & ~7) + 8;
        v.assign(size_t(c) * size_t(stride) * size_t(h), 0.f);
    }
    float* row(int ch, int y) { return v.data() + (size_t(ch) * size_t(h) + size_t(y)) * size_t(stride); }
    const float* row(int ch, int y) const { return const_cast<Planes*>(this)->row(ch, y); }
};

// Four of the results at once, so that each number read is used four times. weights: [out / 4][in][9][4] (Net::load)
NTR_ART_INLINE void conv3(const Planes& in, Planes& out, const float* weights, const float* bias, int from, int to) {
    for (int o = from; o < to; o += 4)
        for (int y = 0; y < out.h; y++)
            for (int x = 0; x < out.w; x += 8) {
                const Eight none{};
                Eight s0 = none + bias[o], s1 = none + bias[o + 1], s2 = none + bias[o + 2], s3 = none + bias[o + 3];
                const float* k = weights + size_t(o) * size_t(in.c) * 9;
                const float* row = in.row(0, y) + x;
                for (int i = 0; i < in.c; i++, row += size_t(in.h) * size_t(in.stride))
                    for (int j = 0; j < 3; j++)
                        for (int n = 0; n < 3; n++, k += 4) {
                            const Eight v = *reinterpret_cast<const Eight*>(row + j * in.stride + n);
                            s0 += v * k[0], s1 += v * k[1], s2 += v * k[2], s3 += v * k[3];
                        }
                float* to4[4] = {out.row(o, y) + x, out.row(o + 1, y) + x, out.row(o + 2, y) + x, out.row(o + 3, y) + x};
                *reinterpret_cast<Eight*>(to4[0]) = s0, *reinterpret_cast<Eight*>(to4[1]) = s1;
                *reinterpret_cast<Eight*>(to4[2]) = s2, *reinterpret_cast<Eight*>(to4[3]) = s3;
                for (float* p : to4)
                    for (int q = 0; q < 8; q++) p[q] = p[q] > 0 ? p[q] : p[q] * .1f;
            }
}
// The transposed one, as four pictures (even and odd rows and columns of the result), three pixels cut from each side.
NTR_ART_INLINE void deconv4(const Planes& in, Planes& out, const float* weights) {  // weights: [in][3][4][4]
    for (int ch = 0; ch < 3; ch++)
        for (int part = 0; part < 4; part++) {
            const int i0 = part >> 1, j0 = part & 1;
            for (int y = 1; y < in.h; y++) {
                float* acc = out.row(ch * 4 + part, y);
                for (int i = 0; i < in.c; i++) {
                    const float* k = weights + (size_t(i) * 3 + size_t(ch)) * 16 + i0 * 4 + j0;
                    const float *a = in.row(i, y), *b = in.row(i, y - 1);
                    for (int x = 1; x < in.w; x += 8) {
                        auto at = [x](const float* p) { return reinterpret_cast<const Eight*>(p + x); };
                        Eight s = *reinterpret_cast<Eight*>(acc + x);
                        s += *at(a) * k[0]; s += *at(a - 1) * k[2];
                        s += *at(b) * k[8]; s += *at(b - 1) * k[10];
                        *reinterpret_cast<Eight*>(acc + x) = s;
                    }
                }
            }
        }
}
using Conv = void (*)(const Planes&, Planes&, const float*, const float*, int, int);
using Deconv = void (*)(const Planes&, Planes&, const float*);
void conv3_plain(const Planes& in, Planes& out, const float* w, const float* b, int from, int to) { conv3(in, out, w, b, from, to); }
void deconv4_plain(const Planes& in, Planes& out, const float* w) { deconv4(in, out, w); }
#ifdef NTR_ART_AVX2
__attribute__((target("avx2"))) void conv3_avx2(const Planes& in, Planes& out, const float* w, const float* b, int from, int to) {
    conv3(in, out, w, b, from, to);
}
__attribute__((target("avx2"))) void deconv4_avx2(const Planes& in, Planes& out, const float* w) { deconv4(in, out, w); }
bool has_avx2() {
#ifdef _WIN32
    return IsProcessorFeaturePresent(40) != 0;  // (PF_AVX2_INSTRUCTIONS_AVAILABLE)
#else
    return __builtin_cpu_supports("avx2") != 0;
#endif
}
#endif

float from_half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : std::ldexp(float(m | 1024), e - 25);  // (none is infinite)
    return h & 0x8000 ? -v : v;
}

struct Net {
    std::vector<float> all;
    std::array<const float*, kLayers + 1> weights{}, bias{};
    bool load() {
        size_t n = 0;
        for (int i = 0; i < kLayers; i++) n += size_t(kPlanes[i]) * size_t(kPlanes[i + 1]) * 9 + size_t(kPlanes[i + 1]);
        n += size_t(kPlanes[kLayers]) * 3 * 16 + 3;
        if (waifu2x::kNetSize != n * 2) return false;
        all.resize(n);
        for (size_t i = 0; i < n; i++)
            all[i] = from_half(uint16_t(waifu2x::kNetData[i * 2] | waifu2x::kNetData[i * 2 + 1] << 8));
        const float* p = all.data();
        for (int i = 0; i <= kLayers; i++) {
            weights[size_t(i)] = p;
            p += i < kLayers ? size_t(kPlanes[i]) * size_t(kPlanes[i + 1]) * 9 : size_t(kPlanes[i]) * 3 * 16;
            bias[size_t(i)] = p;
            p += i < kLayers ? kPlanes[i + 1] : 3;
        }
        // conv3()'s order: four results' numbers side by side.
        std::vector<float> was;
        for (int i = 0; i < kLayers; i++) {
            const size_t ins = size_t(kPlanes[i]) * 9, outs = size_t(kPlanes[i + 1]);
            float* w = all.data() + (weights[size_t(i)] - all.data());
            was.assign(w, w + ins * outs);
            for (size_t o = 0; o < outs; o++)
                for (size_t k = 0; k < ins; k++) w[o / 4 * 4 * ins + k * 4 + o % 4] = was[o * ins + k];
        }
        return true;
    }
};

bool stop(const Work& w) { return w.cancelled && w.cancelled(); }

// One tile of `in` (x0, y0, w x h) into `out` at twice the size. `a`, `b`: kept between tiles.
bool tile(const Net& net, const RomPicture& in, RomPicture& out, int x0, int y0, int w, int h, Planes& a, Planes& b,
          const Work& work) {
    Conv conv = conv3_plain;
    Deconv deconv = deconv4_plain;
#ifdef NTR_ART_AVX2
    static const bool avx2 = has_avx2();
    if (avx2) conv = conv3_avx2, deconv = deconv4_avx2;
#endif
    a.size(3, w + 2 * kHalo, h + 2 * kHalo);
    for (int y = 0; y < a.h; y++) {
        const uint32_t* from = &in.argb[size_t(std::clamp(y0 - kHalo + y, 0, in.h - 1)) * size_t(in.w)];
        for (int x = 0; x < a.w; x++) {
            const uint32_t p = from[std::clamp(x0 - kHalo + x, 0, in.w - 1)];
            for (int c = 0; c < 3; c++) a.row(c, y)[x] = float(p >> (16 - 8 * c) & 255) / 255.f;
        }
    }
    for (int i = 0; i < kLayers; i++) {
        b.size(kPlanes[i + 1], a.w - 2, a.h - 2);
        for (int o = 0; o < b.c; o += 16) {  // (in slices, so that a wish to stop is heard within milliseconds)
            if (stop(work)) return false;
            conv(a, b, net.weights[size_t(i)], net.bias[size_t(i)], o, std::min(o + 16, b.c));
        }
        std::swap(a, b);
    }
    b.size(12, a.w, a.h);
    deconv(a, b, net.weights[kLayers]);
    for (int y = 0; y < 2 * h; y++)
        for (int x = 0; x < 2 * w; x++) {
            const int Y = y + 3, X = x + 3;
            uint32_t p = in.argb[size_t(y0 + y / 2) * size_t(in.w) + size_t(x0 + x / 2)] & 0xFF000000u;
            for (int c = 0; c < 3; c++) {
                const float v = b.row(c * 4 + (Y & 1) * 2 + (X & 1), Y >> 1)[X >> 1] + net.bias[kLayers][c];
                p |= uint32_t(std::clamp(v, 0.f, 1.f) * 255.f + .5f) << (16 - 8 * c);
            }
            out.argb[size_t(y0 * 2 + y) * size_t(out.w) + size_t(x0 * 2 + x)] = p;
        }
    return true;
}

// ---- The logo -------------------------------------------------------------------------------------------------------

using Map = std::vector<float>;  // one number a pixel

Map blurred(const Map& in, int w, int h, float sigma) {
    const int r = std::max(1, int(std::ceil(sigma * 3)));
    std::vector<float> k(size_t(r) + 1);
    float sum = 0;
    for (int i = 0; i <= r; i++) k[size_t(i)] = std::exp(-float(i * i) / (2 * sigma * sigma)), sum += i ? 2 * k[size_t(i)] : k[0];
    Map mid(in.size()), out(in.size());
    for (int pass = 0; pass < 2; pass++)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float s = 0;
                for (int i = -r; i <= r; i++) {
                    const int X = pass ? x : x + i, Y = pass ? y + i : y;
                    if (X >= 0 && X < w && Y >= 0 && Y < h) s += (pass ? mid : in)[size_t(Y * w + X)] * k[size_t(std::abs(i))];
                }
                (pass ? out : mid)[size_t(y * w + x)] = s / sum;
            }
    return out;
}
Map grown(const Map& in, int w, int h, float radius) {
    Map out(in.size());
    const int r = int(std::ceil(radius));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float m = 0;
            for (int j = -r; j <= r; j++)
                for (int i = -r; i <= r; i++)
                    if (float(i * i + j * j) <= radius * radius && x + i >= 0 && x + i < w && y + j >= 0 && y + j < h)
                        m = std::max(m, in[size_t((y + j) * w + x + i)]);
            out[size_t(y * w + x)] = m;
        }
    return out;
}

// Twice the size, plainly: each pixel between its neighbours.
RomPicture doubled(const RomPicture& in) {
    RomPicture out;
    out.w = in.w * 2, out.h = in.h * 2;
    out.argb.resize(size_t(out.w) * size_t(out.h));
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
            const int x0 = (x - 1) >> 1, y0 = (y - 1) >> 1;  // (the nearest one weighs three quarters)
            const int fx = x & 1 ? 1 : 3, fy = y & 1 ? 1 : 3;
            uint32_t p = 0;
            auto at = [&](int X, int Y) { return in.argb[size_t(std::clamp(Y, 0, in.h - 1)) * size_t(in.w) + size_t(std::clamp(X, 0, in.w - 1))]; };
            const uint32_t q[4] = {at(x0, y0), at(x0 + 1, y0), at(x0, y0 + 1), at(x0 + 1, y0 + 1)};
            for (int s = 0; s < 32; s += 8) {
                const int t = (int(q[0] >> s & 255) * (4 - fx) + int(q[1] >> s & 255) * fx) * (4 - fy) +
                              (int(q[2] >> s & 255) * (4 - fx) + int(q[3] >> s & 255) * fx) * fy;
                p |= uint32_t((t + 8) / 16) << s;
            }
            out.argb[size_t(y) * size_t(out.w) + size_t(x)] = p;
        }
    return out;
}

// The colours carried on past the logo's edge, all opaque: enlarging then mixes in no black.
RomPicture carried_on(RomPicture p) {
    for (int step = 0; step < 8; step++) {
        const RomPicture from = p;
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                uint32_t& q = p.argb[size_t(y) * size_t(p.w) + size_t(x)];
                if (q >> 24) continue;
                uint32_t n = 0, sum[3] = {};
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++) {
                        if (x + i < 0 || x + i >= p.w || y + j < 0 || y + j >= p.h) continue;
                        const uint32_t v = from.argb[size_t(y + j) * size_t(p.w) + size_t(x + i)];
                        if (!(v >> 24)) continue;
                        n++;
                        for (int c = 0; c < 3; c++) sum[c] += v >> (8 * c) & 255;
                    }
                if (n) q = 0xFF000000u | sum[2] / n << 16 | sum[1] / n << 8 | sum[0] / n;
            }
    }
    for (uint32_t& q : p.argb) q |= 0xFF000000u;
    return p;
}

// ---- Kept files ----------------------------------------------------------------------------------------------------

bool load(const fs::path& file, RomPicture& out) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    out = {};
    return decode_png(d, out.argb, out.w, out.h) && !out.empty();
}
void store(const fs::path& file, const RomPicture& p, bool alpha) {  // (written aside first: never half a file)
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path tmp = file;
    tmp += ".tmp";
    const std::vector<uint8_t> d = encode_png(p.argb.data(), p.w, p.h, alpha);
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
        f.close();
        if (!f) {
            fs::remove(tmp, ec);
            return;
        }
    }
    fs::rename(tmp, file, ec);
    if (ec) fs::remove(tmp, ec);
}

}  // namespace

std::span<const Painting> paintings(const std::string& game) {
    if (game == "ph") return kPh;
    if (game == "st") return kSt;
    return {};
}

int next_turn(const std::string& game, int last) {
    const int n = int(paintings(game).size());
    return n <= 0 || last < 0 ? 0 : (last % n + 1) % n;
}

bool read(const fs::path& rom, const std::string& game, int index, Art& out) {
    const auto all = paintings(game);
    if (index < 0 || size_t(index) >= all.size()) return false;
    RomFile r(rom);
    const std::string file = all[size_t(index)].file;
    const LogoPlace& place = logo_place(game);
    if (!picture(r.file(file + ".ntft"), r.file(file + ".ntfp"), kPaintW, kPaintH, false, out.painting)) return false;
    const auto files = rom_art::narc(r.file(place.file));
    if (files.size() <= std::max(place.palette, place.picture)) return false;
    return picture(rom_art::unpack(files[place.picture].data), rom_art::unpack(files[place.palette].data), kLogoW, kLogoH,
                   true, out.logo);
}

bool upscale(const RomPicture& in, RomPicture& out, const Work& work) {
    Net net;
    if (in.empty() || !net.load()) return false;
    out = {};
    out.w = in.w * 2, out.h = in.h * 2;
    out.argb.assign(size_t(out.w) * size_t(out.h), 0);
    const int across = (in.w + kTile - 1) / kTile, down = (in.h + kTile - 1) / kTile;
    std::atomic<int> next{0};
    std::atomic<bool> ok{true};
    auto run = [&] {
        Planes a, b;
        for (int i; ok && (i = next++) < across * down;) {
            const int x = i % across * kTile, y = i / across * kTile;
            if (!tile(net, in, out, x, y, std::min(kTile, in.w - x), std::min(kTile, in.h - y), a, b, work)) ok = false;
        }
    };
    std::vector<std::thread> more;
    for (int i = 1; i < work.threads; i++)
        more.emplace_back([&] {
            if (work.on_thread) work.on_thread();
            run();
        });
    run();
    for (std::thread& t : more) t.join();
    return ok;
}

RomPicture finish_logo(const RomPicture& logo, const std::string& game, bool fine, const Work& work) {
    if (logo.empty()) return {};
    // Room for the shadow around what is drawn.
    int x0 = logo.w, y0 = logo.h, x1 = -1, y1 = -1;
    for (int y = 0; y < logo.h; y++)
        for (int x = 0; x < logo.w; x++)
            if (logo.argb[size_t(y) * size_t(logo.w) + size_t(x)] >> 24)
                x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    if (x1 < 0) return {};
    constexpr int kRoom = 6;
    x0 -= kRoom, y0 -= kRoom, x1 += kRoom, y1 += kRoom;
    RomPicture small, mask;
    small.w = mask.w = x1 - x0 + 1, small.h = mask.h = y1 - y0 + 1;
    small.argb.assign(size_t(small.w) * size_t(small.h), 0);
    for (int y = std::max(0, y0); y <= std::min(y1, logo.h - 1); y++)
        for (int x = std::max(0, x0); x <= std::min(x1, logo.w - 1); x++)
            small.argb[size_t(y - y0) * size_t(small.w) + size_t(x - x0)] = logo.argb[size_t(y) * size_t(logo.w) + size_t(x)];
    for (uint32_t q : small.argb) mask.argb.push_back(q >> 24 ? 0xFFFFFFFFu : 0xFF000000u);
    small = carried_on(std::move(small));
    RomPicture colour;
    const RomPicture shape = doubled(mask);  // (the network would keep the steps of its outline)
    if (!fine) colour = doubled(small);
    else if (!upscale(small, colour, work)) return {};

    const int w = colour.w, h = colour.h;
    const size_t n = size_t(w) * size_t(h);
    const LogoPlace& place = logo_place(game);
    Map cover(n), words(n, 0.f);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const size_t i = size_t(y * w + x);
            cover[i] = float(shape.argb[i] >> 8 & 255) / 255.f;
            const int sx = x / 2 + x0, sy = y / 2 + y0;
            if (sx >= place.x0 && sx < place.x1 && sy >= place.y0 && sy < place.y1) words[i] = cover[i];
        }
    const Map ring = blurred(grown(words, w, h, 2.5f), w, h, .5f);
    Map whole(n);
    for (size_t i = 0; i < n; i++) whole[i] = cover[i] + std::min(ring[i] * 1.3f, 1.f) * (1 - cover[i]);
    const Map shadow = blurred(grown(whole, w, h, 1.f), w, h, 3.5f);
    RomPicture out;
    out.w = w, out.h = h;
    out.argb.resize(n);
    static constexpr float kEdge[3] = {1.f, .96f, .84f};
    for (size_t i = 0; i < n; i++) {
        const float a = cover[i], r = std::min(ring[i] * 1.3f, 1.f) * (1 - a);
        const float all = whole[i] + std::min(shadow[i] * .85f, 1.f) * (1 - whole[i]);
        uint32_t p = uint32_t(std::clamp(all, 0.f, 1.f) * 255.f + .5f) << 24;
        if (all > .003f)
            for (int c = 0; c < 3; c++) {
                const float v = (float(colour.argb[i] >> (16 - 8 * c) & 255) / 255.f * a + kEdge[c] * r) / all;
                p |= uint32_t(std::clamp(v, 0.f, 1.f) * 255.f + .5f) << (16 - 8 * c);
            }
        out.argb[i] = p;
    }
    return out;
}

std::string cache_key(const fs::path& rom) {
    std::error_code ec;
    if (rom.empty() || !fs::is_regular_file(rom, ec)) return {};
    const auto size = fs::file_size(rom, ec);
    if (ec) return {};
    const auto time = fs::last_write_time(rom, ec).time_since_epoch().count();
    if (ec) return {};
    const auto path = rom.u8string();
    const std::string s = std::string(path.begin(), path.end()) + "|" + std::to_string(size) + "|" +
                          std::to_string((long long)time) + "|" + std::to_string(kVersion);
    uint64_t h = 0xCBF29CE484222325ull;
    for (const char c : s) h = (h ^ uint8_t(c)) * 0x100000001B3ull;
    std::string out(16, '0');
    for (int i = 15; i >= 0; i--, h >>= 4) out[size_t(i)] = "0123456789abcdef"[h & 15];
    return out;
}

fs::path cache_file(const fs::path& game_dir, const std::string& key, const std::string& what) {
    return game_dir / kFolder / (key + "-" + what + ".png");
}

bool make(const std::string& game, const fs::path& rom, const fs::path& game_dir, int first, int count, const Work& work,
          const std::function<void(const Art&, bool)>& publish) {
    const auto all = paintings(game);
    const std::string key = cache_key(rom);
    if (all.empty() || key.empty()) return false;
    std::error_code ec;
    {
        std::vector<fs::path> old;  // another ROM's, another version's, one broken off
        for (const auto& e : fs::directory_iterator(game_dir / kFolder, ec)) {
            const auto name = e.path().filename().u8string();
            const std::string s(name.begin(), name.end());
            if (s.rfind(key + "-", 0) != 0 || e.path().extension() != ".png") old.push_back(e.path());
        }
        for (const fs::path& p : old) fs::remove(p, ec);
    }
    const int n = int(all.size());
    count = std::clamp(count, 1, n);
    first = std::clamp(first, 0, n - 1);
    const fs::path logo_file = cache_file(game_dir, key, "logo");
    Art done;  // (the logo is the same for every painting)
    bool have_logo = load(logo_file, done.logo);
    for (int i = 0; i < count; i++) {
        const int which = (first + i) % n;
        if (stop(work)) return false;
        std::string name = all[size_t(which)].file;
        name = name.substr(name.rfind('/') + 1);
        const fs::path file = cache_file(game_dir, key, name);
        if ((i > 0 || !publish) && have_logo && fs::is_regular_file(file, ec)) continue;
        if (i == 0 && have_logo && load(file, done.painting)) {
            if (publish) publish(done, true);
            continue;
        }
        Art source;
        if (!read(rom, game, which, source)) {
            if (i == 0) return false;
            continue;
        }
        if (i == 0 && publish) {
            Art plain{source.painting, done.logo.empty() ? finish_logo(source.logo, game, false, work) : done.logo};
            if (plain.empty()) return false;
            publish(plain, false);
        }
        if (done.logo.empty()) {
            done.logo = finish_logo(source.logo, game, true, work);
            if (done.logo.empty()) return false;
            store(logo_file, done.logo, true);
            have_logo = true;
        }
        RomPicture half;
        if (!upscale(source.painting, half, work) || !upscale(half, done.painting, work)) return false;
        store(file, done.painting, false);
        if (i == 0 && publish) publish(done, true);
    }
    return true;
}

void remove(const fs::path& game_dir) {
    std::error_code ec;
    fs::remove_all(game_dir / kFolder, ec);
}

}  // namespace ntr::launcher_art
