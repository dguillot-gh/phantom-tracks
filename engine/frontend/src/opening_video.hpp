#pragma once
// A trial (Launcher options > Play the openings, off by default): each game's opening as a short silent loop behind its
// side of the launcher. The game itself draws it once, in a hidden window, from the player's own ROM
// (--record-opening FILE --record-key KEY, OpeningRecorder), and the launcher plays the file (pc_launcher_openings.hpp).
// Nothing of a game is in this repository or the download.
//
// The file is a row of JPEG pictures. SDL reads JPEG by itself (SDL_PIXELFORMAT_MJPG), so only the writing is here:
// no video library is needed. No SDL in this header, so the tests need none.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace ntr::opening_video {

inline constexpr int kVersion = 3;                 // another look of the file: made again
inline constexpr int kFps = 30, kStep = 2;         // every second frame of the game's 60
inline constexpr int kWindowW = 1280, kWindowH = 720;  // the game's (hidden) window
inline constexpr int kW = 1120, kH = 720;          // its middle: what is beside the logo strip (no side of Split is wider)
inline constexpr int kQuality = 72;
inline constexpr int kBlend = 15;                  // the pictures at the end that turn into those at the start
inline constexpr const char* kFolder = "launcher_opening";  // in the game's data folder
inline constexpr const char* kFile = "opening.ptv";

// Which frames of the game, from its start with no input (USA releases; no logo, no text).
struct Range { uint64_t first, last; };
inline constexpr Range kRangePH{1030, 2210};  // the gull meets the ship .. the ship from the front
inline constexpr Range kRangeST{1210, 2320};  // the train comes round .. it is gone past the tower

// ---- A baseline JPEG, 4:2:0, with the standard tables (ITU T.81 annex K) ----
namespace jpeg {
inline constexpr uint8_t kZig[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                     41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                     30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
inline constexpr uint8_t kLumaQ[64] = {16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57,
                                       69, 56, 14, 17, 22, 29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64,
                                       81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
inline constexpr uint8_t kChromaQ[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
                                         99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                                         99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
inline constexpr uint8_t kDcBits[2][16] = {{0, 1, 5, 1, 1, 1, 1, 1, 1}, {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1}};
inline constexpr uint8_t kDcVals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
inline constexpr uint8_t kAcBits[2][16] = {{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7D},
                                           {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77}};
inline constexpr uint8_t kAcVals[2][162] = {
    {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81,
     0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18,
     0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
     0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75,
     0x76, 0x77, 0x78, 0x79, 0x7A, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
     0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3,
     0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5,
     0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA},
    {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08,
     0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15, 0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25,
     0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47,
     0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74,
     0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
     0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA,
     0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE2, 0xE3, 0xE4,
     0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA}};

struct Codes {
    uint16_t code[256] = {};
    uint8_t size[256] = {};
    Codes(const uint8_t* bits, const uint8_t* vals) {
        int k = 0, c = 0;
        for (int len = 1; len <= 16; len++, c <<= 1)
            for (int i = 0; i < bits[len - 1]; i++, k++) code[vals[k]] = uint16_t(c++), size[vals[k]] = uint8_t(len);
    }
};
struct Bits {
    std::vector<uint8_t>& out;
    uint32_t hold = 0;
    int n = 0;
    void put(uint32_t v, int len) {
        hold = hold << len | (v & ((1u << len) - 1)), n += len;
        while (n >= 8) {
            const uint8_t b = uint8_t(hold >> (n - 8));
            out.push_back(b);
            if (b == 0xFF) out.push_back(0);
            n -= 8;
        }
    }
};
// The forward transform (Arai, Agui, Nakajima), its scale taken into the quantiser.
inline void fdct(float* d, int step) {
    const float t0 = d[0] + d[7 * step], t7 = d[0] - d[7 * step], t1 = d[step] + d[6 * step], t6 = d[step] - d[6 * step];
    const float t2 = d[2 * step] + d[5 * step], t5 = d[2 * step] - d[5 * step], t3 = d[3 * step] + d[4 * step],
                t4 = d[3 * step] - d[4 * step];
    const float a0 = t0 + t3, a3 = t0 - t3, a1 = t1 + t2, a2 = t1 - t2;
    const float z1 = (a2 + a3) * .707106781f;
    d[0] = a0 + a1, d[4 * step] = a0 - a1, d[2 * step] = a3 + z1, d[6 * step] = a3 - z1;
    const float b0 = t4 + t5, b1 = t5 + t6, b2 = t6 + t7;
    const float z5 = (b0 - b2) * .382683433f, z2 = b0 * .541196100f + z5, z4 = b2 * 1.306562965f + z5, z3 = b1 * .707106781f;
    const float z11 = t7 + z3, z13 = t7 - z3;
    d[5 * step] = z13 + z2, d[3 * step] = z13 - z2, d[step] = z11 + z4, d[7 * step] = z11 - z4;
}
}  // namespace jpeg

// `px`: 0xAARRGGBB rows, `pitch` pixels apart. Appended to `out`.
inline void encode_jpeg(const uint32_t* px, int w, int h, int pitch, int quality, std::vector<uint8_t>& out) {
    using namespace jpeg;
    static const Codes dc[2] = {{kDcBits[0], kDcVals}, {kDcBits[1], kDcVals}}, ac[2] = {{kAcBits[0], kAcVals[0]}, {kAcBits[1], kAcVals[1]}};
    quality = std::clamp(quality, 1, 100);
    const int s = quality < 50 ? 5000 / quality : 200 - quality * 2;
    uint8_t q[2][64];
    float scale[2][64];
    static constexpr float kAan[8] = {1, 1.387039845f, 1.306562965f, 1.175875602f, 1, .785694958f, .541196100f, .275899379f};
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < 64; i++) {
            q[t][i] = uint8_t(std::clamp(((t ? kChromaQ : kLumaQ)[i] * s + 50) / 100, 1, 255));
            scale[t][i] = 1 / (q[t][i] * kAan[i >> 3] * kAan[i & 7] * 8);
        }
    const auto b = [&](std::initializer_list<int> v) { for (int x : v) out.push_back(uint8_t(x)); };
    b({0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0xFF, 0xDB, 0, 132});
    for (int t = 0; t < 2; t++) {
        b({t});
        for (int i = 0; i < 64; i++) out.push_back(q[t][kZig[i]]);
    }
    b({0xFF, 0xC0, 0, 17, 8, h >> 8, h & 255, w >> 8, w & 255, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1, 0xFF, 0xC4, 418 >> 8, 418 & 255});
    for (int t = 0; t < 2; t++) {
        b({t}), out.insert(out.end(), kDcBits[t], kDcBits[t] + 16), out.insert(out.end(), kDcVals, kDcVals + 12);
        b({0x10 | t}), out.insert(out.end(), kAcBits[t], kAcBits[t] + 16), out.insert(out.end(), kAcVals[t], kAcVals[t] + 162);
    }
    b({0xFF, 0xDA, 0, 12, 3, 1, 0, 2, 0x11, 3, 0x11, 0, 63, 0});
    Bits bits{out};
    int last[3] = {};
    const auto block = [&](float* d, int part) {
        const int t = part ? 1 : 0;
        for (int i = 0; i < 8; i++) fdct(d + i * 8, 1);
        for (int i = 0; i < 8; i++) fdct(d + i, 8);
        int v[64];
        for (int i = 0; i < 64; i++) {
            const float x = d[kZig[i]] * scale[t][kZig[i]];
            v[i] = int(x < 0 ? x - .5f : x + .5f);
        }
        const auto number = [&](int x) {  // its length, then its bits
            int a = x < 0 ? -x : x, len = 0;
            while (a) a >>= 1, len++;
            return std::pair<int, uint32_t>{len, uint32_t(x < 0 ? x - 1 : x)};
        };
        const auto [dl, dv] = number(v[0] - last[part]);
        last[part] = v[0];
        bits.put(dc[t].code[dl], dc[t].size[dl]);
        if (dl) bits.put(dv, dl);
        int end = 63;
        while (end > 0 && !v[end]) end--;
        for (int i = 1, run = 0; i <= end; i++) {
            if (!v[i]) { run++; continue; }
            for (; run > 15; run -= 16) bits.put(ac[t].code[0xF0], ac[t].size[0xF0]);
            const auto [l, x] = number(v[i]);
            bits.put(ac[t].code[run << 4 | l], ac[t].size[run << 4 | l]);
            bits.put(x, l);
            run = 0;
        }
        if (end < 63) bits.put(ac[t].code[0], ac[t].size[0]);
    };
    float y[256], cb[64], cr[64], d[64];
    for (int my = 0; my < h; my += 16)
        for (int mx = 0; mx < w; mx += 16) {
            std::memset(cb, 0, sizeof cb), std::memset(cr, 0, sizeof cr);
            for (int j = 0; j < 16; j++) {
                const uint32_t* row = px + size_t(std::min(my + j, h - 1)) * size_t(pitch);
                for (int i = 0; i < 16; i++) {
                    const uint32_t p = row[std::min(mx + i, w - 1)];
                    const float r = float(p >> 16 & 255), g = float(p >> 8 & 255), bl = float(p & 255);
                    const int c = (j >> 1) * 8 + (i >> 1);
                    y[j * 16 + i] = .299f * r + .587f * g + .114f * bl - 128;
                    cb[c] += (-.168736f * r - .331264f * g + .5f * bl) * .25f;
                    cr[c] += (.5f * r - .418688f * g - .081312f * bl) * .25f;
                }
            }
            for (int k = 0; k < 4; k++) {
                for (int j = 0; j < 8; j++) std::memcpy(d + j * 8, y + ((k >> 1) * 8 + j) * 16 + (k & 1) * 8, 8 * sizeof(float));
                block(d, 0);
            }
            block(cb, 1), block(cr, 2);
        }
    bits.put(0x7F, 7);
    b({0xFF, 0xD9});
}

// ---- The file: a header, then each picture with its length before it ----
inline constexpr char kMagic[8] = {'P', 'T', 'O', 'P', 'E', 'N', '0', '1'};
inline constexpr uint32_t kMaxFrame = 4u << 20, kMaxFrames = 30 * 60;

struct File {
    std::FILE* f = nullptr;
    File() = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { close(); }
    void close() { if (f) std::fclose(f); f = nullptr; }
    bool open(const std::filesystem::path& p, bool write) {
        close();
#ifdef _WIN32
        f = _wfopen(p.wstring().c_str(), write ? L"wb" : L"rb");
#else
        f = std::fopen(p.string().c_str(), write ? "wb" : "rb");
#endif
        return f != nullptr;
    }
};

// Written to a .part file, put in place when it is whole.
class Writer {
public:
    bool open(const std::filesystem::path& path, const std::string& key, int w, int h) {
        path_ = path, part_ = path, part_ += ".part", key_ = key, w_ = w, h_ = h, count_ = 0;
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        return file_.open(part_, true) && header();
    }
    bool add(const std::vector<uint8_t>& jpeg) {
        const uint32_t n = uint32_t(jpeg.size());
        count_++;
        return ok_ = ok_ && file_.f && std::fwrite(&n, 4, 1, file_.f) == 1 && std::fwrite(jpeg.data(), 1, n, file_.f) == n;
    }
    bool finish() {
        std::error_code ec;
        const bool whole = ok_ && file_.f && count_ && std::fseek(file_.f, 0, SEEK_SET) == 0 && header() && std::fflush(file_.f) == 0;
        file_.close();
        if (whole) std::filesystem::rename(part_, path_, ec);
        if (!whole || ec) { std::filesystem::remove(part_, ec); return false; }
        return true;
    }

private:
    bool header() {
        const uint32_t v[5] = {uint32_t(w_), uint32_t(h_), uint32_t(kFps), count_, uint32_t(key_.size())};
        return ok_ = ok_ && std::fwrite(kMagic, 1, 8, file_.f) == 8 && std::fwrite(v, 4, 5, file_.f) == 5 &&
                     std::fwrite(key_.data(), 1, key_.size(), file_.f) == key_.size();
    }
    std::filesystem::path path_, part_;
    std::string key_;
    File file_;
    int w_ = 0, h_ = 0;
    uint32_t count_ = 0;
    bool ok_ = true;
};

class Reader {
public:
    int w = 0, h = 0, fps = kFps;
    uint32_t count = 0;
    // False: none, not whole, or another ROM's or version's (`key`).
    bool open(const std::filesystem::path& path, const std::string& key) {
        if (!file_.open(path, false)) return false;
        char magic[8];
        uint32_t v[5];
        std::string k(key.size(), 0);
        const bool ok = std::fread(magic, 1, 8, file_.f) == 8 && !std::memcmp(magic, kMagic, 8) && std::fread(v, 4, 5, file_.f) == 5 &&
                        v[0] >= 16 && v[0] <= 4096 && v[1] >= 16 && v[1] <= 4096 && !(v[0] & 1) && !(v[1] & 1) && v[2] >= 1 &&
                        v[2] <= 60 && v[3] >= 1 && v[3] <= kMaxFrames && v[4] == key.size() &&
                        std::fread(k.data(), 1, k.size(), file_.f) == k.size() && k == key;
        if (!ok) { file_.close(); return false; }
        w = int(v[0]), h = int(v[1]), fps = int(v[2]), count = v[3];
        start_ = std::ftell(file_.f), at_ = 0;
        return true;
    }
    // The next picture, round and round.
    bool next(std::vector<uint8_t>& jpeg) {
        if (!file_.f) return false;
        if (at_ >= count) {
            if (std::fseek(file_.f, start_, SEEK_SET)) return false;
            at_ = 0;
        }
        uint32_t n = 0;
        if (std::fread(&n, 4, 1, file_.f) != 1 || n < 4 || n > kMaxFrame) return false;
        jpeg.resize(n);
        at_++;
        return std::fread(jpeg.data(), 1, n, file_.f) == n;
    }
    void close() { file_.close(); }
    bool rewind() { return at_ = 0, file_.f && std::fseek(file_.f, start_, SEEK_SET) == 0; }
    uint32_t at() const { return at_; }

private:
    File file_;
    long start_ = 0;
    uint32_t at_ = 0;
};

// The game's side: the middle of its window every second frame. The last pictures turn into the first ones, so the loop
// has no jump: the file starts after those, at picture kBlend.
class Recorder {
public:
    bool on() const { return on_; }
    uint64_t last() const { return range_.last; }
    bool start(const std::filesystem::path& file, const std::string& key, Range range) {
        range_ = range;
        total_ = int((range.last - range.first) / kStep);
        return on_ = total_ > 2 * kBlend && writer_.open(file, key, kW, kH);
    }
    bool wants(uint64_t f) const { return on_ && f >= range_.first && (f - range_.first) % kStep == 0 && at_ < total_; }
    // The window's picture. True when the file is whole (or has failed: on() is false).
    bool add(const std::vector<uint32_t>& px, int w, int h) {
        if (!on_) return true;
        if (w < kW || h < kH || px.size() < size_t(w) * size_t(h)) return on_ = false, true;
        std::vector<uint32_t> p(size_t(kW) * kH);
        for (int y = 0; y < kH; y++)
            std::memcpy(p.data() + size_t(y) * kW, px.data() + size_t((h - kH) / 2 + y) * size_t(w) + size_t((w - kW) / 2), size_t(kW) * 4);
        if (at_ < kBlend) {
            if (flat(p)) return on_ = false, true;  // (a hidden window gave nothing: no file)
            head_.push_back(std::move(p));
        } else {
            if (const int k = at_ - (total_ - kBlend); k >= 0) blend(p, head_[size_t(k)], (k + 1) * 256 / (kBlend + 1));
            jpeg_.clear();
            encode_jpeg(p.data(), kW, kH, kW, kQuality, jpeg_);
            if (!writer_.add(jpeg_)) return on_ = false, true;
        }
        if (++at_ < total_) return false;
        on_ = writer_.finish();
        return true;
    }

private:
    static bool flat(const std::vector<uint32_t>& p) {
        for (size_t i = 0; i < p.size(); i += 997)
            if ((p[i] ^ p[0]) & 0xF0F0F0) return false;
        return true;
    }
    static void blend(std::vector<uint32_t>& a, const std::vector<uint32_t>& b, int k) {
        for (size_t i = 0; i < a.size(); i++) {
            const uint32_t x = a[i], y = b[i];
            const uint32_t rb = (((x & 0xFF00FF) * uint32_t(256 - k) + (y & 0xFF00FF) * uint32_t(k)) >> 8) & 0xFF00FF;
            const uint32_t g = (((x & 0xFF00) * uint32_t(256 - k) + (y & 0xFF00) * uint32_t(k)) >> 8) & 0xFF00;
            a[i] = 0xFF000000u | rb | g;
        }
    }
    Range range_{};
    int total_ = 0, at_ = 0;
    bool on_ = false;
    Writer writer_;
    std::vector<std::vector<uint32_t>> head_;
    std::vector<uint8_t> jpeg_;
};

}  // namespace ntr::opening_video
