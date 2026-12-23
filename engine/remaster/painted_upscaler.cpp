// Implementation of the 3-Stage Painted (Kuwahara) texture upscaler and ROM baker.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "painted_upscaler.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>

namespace ntr::remaster {

namespace {

constexpr uint32_t kPtxMagic = 0x31585450u;  // "PTX1" little-endian
constexpr uint32_t kMaxBakedSide = 8192u;       // (a DS texture is 1024 at most, times 4, with room to spare)

struct FloatRGBA {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

inline float clampf(float v, float lo, float hi) noexcept {
    return std::max(lo, std::min(hi, v));
}

inline int clampi(int v, int lo, int hi) noexcept {
    return std::max(lo, std::min(hi, v));
}

inline float luma(const FloatRGBA& p) noexcept {
    return 0.299f * p.r + 0.587f * p.g + 0.114f * p.b;
}

inline float cubic_weight(float x) noexcept {
    // Catmull-Rom spline kernel (a = -0.5)
    x = std::fabs(x);
    if (x < 1.0f) {
        return 1.5f * x * x * x - 2.5f * x * x + 1.0f;
    }
    if (x < 2.0f) {
        return -0.5f * x * x * x + 2.5f * x * x - 4.0f * x + 2.0f;
    }
    return 0.0f;
}

inline FloatRGBA sample_premul(const std::vector<FloatRGBA>& img, int w, int h, int x, int y) noexcept {
    return img[static_cast<size_t>(clampi(y, 0, h - 1)) * static_cast<size_t>(w) +
               static_cast<size_t>(clampi(x, 0, w - 1))];
}

// Stage 1: Directional Cubic upscale in premultiplied alpha space.
void stage1_directional_cubic(const std::vector<FloatRGBA>& src,
                              int src_w,
                              int src_h,
                              int scale,
                              std::vector<FloatRGBA>& dst) {
    const int dst_w = src_w * scale;
    const int dst_h = src_h * scale;
    dst.assign(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h), FloatRGBA{});

    const float inv_scale = 1.0f / static_cast<float>(scale);

    for (int dy = 0; dy < dst_h; ++dy) {
        const float sy = (static_cast<float>(dy) + 0.5f) * inv_scale - 0.5f;
        const int iy = static_cast<int>(std::floor(sy));
        const float fy = sy - static_cast<float>(iy);

        for (int dx = 0; dx < dst_w; ++dx) {
            const float sx = (static_cast<float>(dx) + 0.5f) * inv_scale - 0.5f;
            const int ix = static_cast<int>(std::floor(sx));
            const float fx = sx - static_cast<float>(ix);

            // Estimate local edge gradient magnitude along X vs Y on premultiplied luminance.
            const float lx_m = luma(sample_premul(src, src_w, src_h, ix - 1, iy));
            const float lx_p = luma(sample_premul(src, src_w, src_h, ix + 1, iy));
            const float ly_m = luma(sample_premul(src, src_w, src_h, ix, iy - 1));
            const float ly_p = luma(sample_premul(src, src_w, src_h, ix, iy + 1));
            const float gx = std::fabs(lx_p - lx_m);
            const float gy = std::fabs(ly_p - ly_m);
            const float aniso = clampf((gx + gy) * 2.0f, 0.0f, 1.0f);
            // Bias slightly toward the tangent axis across sharp edges.
            const float wx_bias = (gx > gy) ? (1.0f - 0.25f * aniso) : (1.0f + 0.15f * aniso);
            const float wy_bias = (gy > gx) ? (1.0f - 0.25f * aniso) : (1.0f + 0.15f * aniso);

            FloatRGBA acc{};
            float w_sum = 0.0f;
            for (int ky = -1; ky <= 2; ++ky) {
                const float wy = cubic_weight((static_cast<float>(ky) - fy) * wy_bias);
                for (int kx = -1; kx <= 2; ++kx) {
                    const float wx = cubic_weight((static_cast<float>(kx) - fx) * wx_bias);
                    const float w = wx * wy;
                    const FloatRGBA p = sample_premul(src, src_w, src_h, ix + kx, iy + ky);
                    acc.r += p.r * w;
                    acc.g += p.g * w;
                    acc.b += p.b * w;
                    acc.a += p.a * w;
                    w_sum += w;
                }
            }
            if (std::fabs(w_sum) > 1e-6f) {
                const float inv_w = 1.0f / w_sum;
                acc.r = clampf(acc.r * inv_w, 0.0f, 1.0f);
                acc.g = clampf(acc.g * inv_w, 0.0f, 1.0f);
                acc.b = clampf(acc.b * inv_w, 0.0f, 1.0f);
                acc.a = clampf(acc.a * inv_w, 0.0f, 1.0f);
            }
            dst[static_cast<size_t>(dy) * static_cast<size_t>(dst_w) + static_cast<size_t>(dx)] = acc;
        }
    }
}

// Stage 2: Kuwahara filter (radius 1 => 3x3, radius 2 => 5x5) quadrant-variance smoothing.
void stage2_kuwahara(const std::vector<FloatRGBA>& src,
                     int w,
                     int h,
                     int radius,
                     std::vector<FloatRGBA>& dst) {
    dst.assign(static_cast<size_t>(w) * static_cast<size_t>(h), FloatRGBA{});

    const int q_x0[4] = {-radius, 0, -radius, 0};
    const int q_x1[4] = {0, radius, 0, radius};
    const int q_y0[4] = {-radius, -radius, 0, 0};
    const int q_y1[4] = {0, 0, radius, radius};

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            FloatRGBA best_mean = sample_premul(src, w, h, x, y);
            float best_var = 1e9f;

            for (int q = 0; q < 4; ++q) {
                FloatRGBA sum{};
                float lum_sum = 0.0f;
                float lum_sq = 0.0f;
                int count = 0;

                for (int ky = q_y0[q]; ky <= q_y1[q]; ++ky) {
                    for (int kx = q_x0[q]; kx <= q_x1[q]; ++kx) {
                        const FloatRGBA p = sample_premul(src, w, h, x + kx, y + ky);
                        const float l = luma(p);
                        sum.r += p.r;
                        sum.g += p.g;
                        sum.b += p.b;
                        sum.a += p.a;
                        lum_sum += l;
                        lum_sq += l * l;
                        ++count;
                    }
                }

                if (count == 0) continue;
                const float inv_c = 1.0f / static_cast<float>(count);
                const float mean_l = lum_sum * inv_c;
                const float var = std::max(0.0f, lum_sq * inv_c - mean_l * mean_l);
                if (var < best_var) {
                    best_var = var;
                    best_mean = FloatRGBA{sum.r * inv_c, sum.g * inv_c, sum.b * inv_c, sum.a * inv_c};
                }
            }

            dst[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = best_mean;
        }
    }
}

// Stage 3: Fitted Color Boundaries — snaps soft blurred transitions toward nearest dominant
// local dark/light boundary color.
void stage3_fitted_boundaries(const std::vector<FloatRGBA>& src,
                              int w,
                              int h,
                              float strength,
                              std::vector<FloatRGBA>& dst) {
    dst.assign(static_cast<size_t>(w) * static_cast<size_t>(h), FloatRGBA{});
    const float s = clampf(strength, 0.0f, 1.0f);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const FloatRGBA center = sample_premul(src, w, h, x, y);
            const float c_luma = luma(center);

            FloatRGBA lo_col = center;
            FloatRGBA hi_col = center;
            float lo_l = c_luma;
            float hi_l = c_luma;

            for (int ky = -1; ky <= 1; ++ky) {
                for (int kx = -1; kx <= 1; ++kx) {
                    const FloatRGBA p = sample_premul(src, w, h, x + kx, y + ky);
                    const float l = luma(p);
                    if (l < lo_l) {
                        lo_l = l;
                        lo_col = p;
                    }
                    if (l > hi_l) {
                        hi_l = l;
                        hi_col = p;
                    }
                }
            }

            const float range = hi_l - lo_l;
            FloatRGBA out = center;
            if (range > 0.06f && s > 0.0f) {
                const float d_lo = std::fabs(c_luma - lo_l);
                const float d_hi = std::fabs(hi_l - c_luma);
                const FloatRGBA& target = (d_lo < d_hi) ? lo_col : hi_col;
                const float edge_t = clampf(range * 2.0f, 0.0f, 1.0f) * s;
                out.r = center.r + (target.r - center.r) * edge_t;
                out.g = center.g + (target.g - center.g) * edge_t;
                out.b = center.b + (target.b - center.b) * edge_t;
            }
            dst[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = out;
        }
    }
}

bool parse_hex_u64(const std::string& s, uint64_t& out) noexcept {
    if (s.empty()) return false;
    uint64_t val = 0;
    for (char c : s) {
        val <<= 4;
        if (c >= '0' && c <= '9') val |= static_cast<uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') val |= static_cast<uint64_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') val |= static_cast<uint64_t>(c - 'A' + 10);
        else return false;
    }
    out = val;
    return true;
}

}  // namespace

bool upscale_painted_rgba8(const uint8_t* src_rgba8,
                           uint32_t src_w,
                           uint32_t src_h,
                           const PaintedUpscaleParams& params,
                           uint32_t& out_w,
                           uint32_t& out_h,
                           std::vector<uint8_t>& out_rgba8) {
    if (!src_rgba8 || src_w == 0 || src_h == 0 || params.quality == PaintedQuality::Off) {
        return false;
    }

    const int scale = (params.quality == PaintedQuality::High4x) ? 4 : 2;
    const int kuwahara_radius = (params.quality == PaintedQuality::High4x) ? 2 : 1;

    // Convert input RGBA8 -> premultiplied float RGBA so transparent cutouts never bleed fringes.
    const size_t src_count = static_cast<size_t>(src_w) * static_cast<size_t>(src_h);
    std::vector<FloatRGBA> premul(src_count);
    for (size_t i = 0; i < src_count; ++i) {
        const float a = static_cast<float>(src_rgba8[i * 4 + 3]) / 255.0f;
        premul[i].r = (static_cast<float>(src_rgba8[i * 4 + 0]) / 255.0f) * a;
        premul[i].g = (static_cast<float>(src_rgba8[i * 4 + 1]) / 255.0f) * a;
        premul[i].b = (static_cast<float>(src_rgba8[i * 4 + 2]) / 255.0f) * a;
        premul[i].a = a;
    }

    const int dst_w = static_cast<int>(src_w) * scale;
    const int dst_h = static_cast<int>(src_h) * scale;

    std::vector<FloatRGBA> stage1;
    stage1_directional_cubic(premul, static_cast<int>(src_w), static_cast<int>(src_h), scale, stage1);

    std::vector<FloatRGBA> stage2;
    stage2_kuwahara(stage1, dst_w, dst_h, kuwahara_radius, stage2);

    std::vector<FloatRGBA> stage3;
    stage3_fitted_boundaries(stage2, dst_w, dst_h, params.boundary_strength, stage3);

    // Un-premultiply safely back to RGBA8.
    out_w = static_cast<uint32_t>(dst_w);
    out_h = static_cast<uint32_t>(dst_h);
    out_rgba8.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u);

    for (size_t i = 0; i < stage3.size(); ++i) {
        const FloatRGBA& p = stage3[i];
        const float a = clampf(p.a, 0.0f, 1.0f);
        uint8_t out_a = static_cast<uint8_t>(std::lround(a * 255.0f));
        if (params.hard_alpha) {
            out_a = (out_a >= 128u) ? 255u : 0u;
        }
        if (out_a == 0u || a < 1e-4f) {
            out_rgba8[i * 4 + 0] = 0;
            out_rgba8[i * 4 + 1] = 0;
            out_rgba8[i * 4 + 2] = 0;
            out_rgba8[i * 4 + 3] = 0;
        } else {
            const float inv_a = 1.0f / a;
            out_rgba8[i * 4 + 0] = static_cast<uint8_t>(std::lround(clampf(p.r * inv_a, 0.0f, 1.0f) * 255.0f));
            out_rgba8[i * 4 + 1] = static_cast<uint8_t>(std::lround(clampf(p.g * inv_a, 0.0f, 1.0f) * 255.0f));
            out_rgba8[i * 4 + 2] = static_cast<uint8_t>(std::lround(clampf(p.b * inv_a, 0.0f, 1.0f) * 255.0f));
            out_rgba8[i * 4 + 3] = out_a;
        }
    }

    return true;
}

std::string format_baked_texture_filename(const TextureKey& key) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%016llx_%016llx.ptx",
                  static_cast<unsigned long long>(key.tex_hash),
                  static_cast<unsigned long long>(key.pal_hash));
    return std::string(buf);
}

bool write_baked_texture_file(const std::filesystem::path& path,
                              uint32_t width,
                              uint32_t height,
                              const std::vector<uint8_t>& rgba8) {
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (width == 0 || height == 0 || rgba8.size() != expected) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    const uint32_t header[4] = {kPtxMagic, width, height, 0u};
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(reinterpret_cast<const char*>(rgba8.data()), static_cast<std::streamsize>(rgba8.size()));
    out.flush();
    return out.good();
}

bool read_baked_texture_file(const std::filesystem::path& path,
                             uint32_t& out_width,
                             uint32_t& out_height,
                             std::vector<uint8_t>& out_rgba8) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    uint32_t header[4] = {};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in.good() || header[0] != kPtxMagic || header[1] == 0 || header[2] == 0) return false;
    if (header[1] > kMaxBakedSide || header[2] > kMaxBakedSide) return false;  // (a damaged file: no huge allocation)
    const size_t bytes = static_cast<size_t>(header[1]) * static_cast<size_t>(header[2]) * 4u;
    out_rgba8.resize(bytes);
    in.read(reinterpret_cast<char*>(out_rgba8.data()), static_cast<std::streamsize>(bytes));
    if (!in.good()) {
        out_rgba8.clear();
        return false;
    }
    out_width = header[1];
    out_height = header[2];
    return true;
}

BakeStage make_painted_bake_stage(std::vector<BakedTextureInput> inputs,
                                  PaintedUpscaleParams params,
                                  uint32_t max_threads) {
    return BakeStage{
        "textures",
        [inputs = std::move(inputs), params, max_threads](
            const std::filesystem::path& rom_cache_dir,
            const std::function<void(uint32_t, uint32_t)>& report) -> bool {
            const std::filesystem::path tex_dir = rom_cache_dir / "textures";
            std::error_code ec;
            std::filesystem::create_directories(tex_dir, ec);
            if (ec) return false;

            const uint32_t total = static_cast<uint32_t>(inputs.size());
            if (total == 0) {
                report(0, 0);
                return true;
            }

            uint32_t hw = std::thread::hardware_concurrency();
            if (hw == 0) hw = 2;
            uint32_t workers = (max_threads > 0) ? std::min(max_threads, hw) : std::min(hw, 8u);
            workers = std::max(1u, std::min(workers, total));

            std::atomic<uint32_t> next_idx{0};
            uint32_t done_count = 0;  // (under report_mutex)
            std::atomic<bool> failed{false};
            std::mutex report_mutex;

            auto worker_fn = [&]() {
                std::vector<uint8_t> upscaled;
                while (true) {
                    const uint32_t idx = next_idx.fetch_add(1u, std::memory_order_relaxed);
                    if (idx >= total || failed.load(std::memory_order_relaxed)) break;

                    const auto& item = inputs[idx];
                    PaintedUpscaleParams item_params = params;
                    item_params.hard_alpha = item.hard_alpha;

                    uint32_t ow = 0, oh = 0;
                    if (!upscale_painted_rgba8(item.rgba8.data(), item.width, item.height,
                                               item_params, ow, oh, upscaled)) {
                        failed.store(true, std::memory_order_relaxed);
                        break;
                    }
                    const std::filesystem::path out_path = tex_dir / format_baked_texture_filename(item.key);
                    if (!write_baked_texture_file(out_path, ow, oh, upscaled)) {
                        failed.store(true, std::memory_order_relaxed);
                        break;
                    }

                    std::lock_guard<std::mutex> lock(report_mutex);
                    report(++done_count, total);  // (counted under the lock: the progress never goes back)
                }
            };

            std::vector<std::thread> pool;
            pool.reserve(workers);
            for (uint32_t t = 0; t < workers; ++t) {
                pool.emplace_back(worker_fn);
            }
            for (auto& th : pool) {
                th.join();
            }
            return !failed.load(std::memory_order_acquire);
        },
    };
}

void PaintedTextureRegistry::setEnabled(bool enabled) noexcept {
    enabled_.store(enabled, std::memory_order_release);
}

size_t PaintedTextureRegistry::loadFromDirectory(const std::filesystem::path& textures_dir, GameId game_id) {
    std::error_code ec;
    if (!std::filesystem::is_directory(textures_dir, ec)) return 0;

    std::unordered_map<TextureKey, Entry, TextureKeyHash> loaded;
    std::filesystem::directory_iterator it(textures_dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        const auto& dir_entry = *it;
        std::error_code file_ec;
        if (!dir_entry.is_regular_file(file_ec)) continue;
        const std::filesystem::path& p = dir_entry.path();
        if (p.extension() != ".ptx") continue;
        const std::string stem = p.stem().string();
        const size_t sep = stem.find('_');
        if (sep == std::string::npos) continue;

        uint64_t tex_hash = 0, pal_hash = 0;
        if (!parse_hex_u64(stem.substr(0, sep), tex_hash) ||
            !parse_hex_u64(stem.substr(sep + 1), pal_hash)) {
            continue;
        }

        Entry e;
        std::vector<uint8_t> pixels;
        if (read_baked_texture_file(p, e.width, e.height, pixels)) {
            e.rgba8 = std::make_shared<const std::vector<uint8_t>>(std::move(pixels));
            loaded[TextureKey{game_id, tex_hash, pal_hash}] = std::move(e);
        }
    }

    const size_t count = loaded.size();
    std::lock_guard<std::mutex> lock(mutex_);
    entries_ = std::move(loaded);
    return count;
}

bool PaintedTextureRegistry::lookup(const TextureKey& key,
                                    uint32_t& out_width,
                                    uint32_t& out_height,
                                    std::shared_ptr<const std::vector<uint8_t>>& out_rgba8) const {
    if (!enabled_) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end()) return false;
    out_width = it->second.width;
    out_height = it->second.height;
    out_rgba8 = it->second.rgba8;
    return true;
}

void PaintedTextureRegistry::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
}

size_t PaintedTextureRegistry::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

void PaintedTextureRegistry::attachInterceptor(
    ITextureSource& source,
    std::function<void(const TextureKey&, uint32_t, uint32_t, const std::vector<uint8_t>&)> on_hit) {
    if (!enabled_ || !on_hit) {
        source.setUploadInterceptor(nullptr);
        return;
    }
    source.setUploadInterceptor([this, on_hit = std::move(on_hit)](const TextureUploadEvent& ev) {
        if (!enabled_) return;
        uint32_t w = 0, h = 0;
        std::shared_ptr<const std::vector<uint8_t>> rgba;
        if (lookup(ev.key, w, h, rgba) && rgba) {
            on_hit(ev.key, w, h, *rgba);
        }
    });
}

}  // namespace ntr::remaster
