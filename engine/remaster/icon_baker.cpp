// Implementation of upfront ROM-Baked 3D Item Icon atlas baker (Phase 4).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "icon_baker.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>

namespace ntr::remaster {

namespace {

constexpr uint32_t kAtlasMagic = 0x314E4349u;  // "ICN1"

void render_fallback_lit_icon(const ItemIconSpec& spec, std::vector<uint8_t>& out_rgba) {
    out_rgba.assign(static_cast<size_t>(kItemIconSize) * kItemIconSize * 4u, 0u);
    const float center = (static_cast<float>(kItemIconSize) - 1.0f) * 0.5f;
    const float radius = static_cast<float>(kItemIconSize) * 0.36f;

    // Clean top-left directional light vector.
    const float lx = -0.45f, ly = -0.60f, lz = 0.66f;

    for (uint32_t y = 0; y < kItemIconSize; ++y) {
        for (uint32_t x = 0; x < kItemIconSize; ++x) {
            const float dx = static_cast<float>(x) - center;
            const float dy = static_cast<float>(y) - center;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > radius) continue;

            const float nx = dx / radius;
            const float ny = dy / radius;
            const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
            const float ndotl = std::max(0.25f, nx * lx + ny * ly + nz * lz);
            const float rim = std::pow(1.0f - nz, 3.0f) * 0.35f;

            const float r = std::clamp(spec.tint_r * ndotl + rim, 0.0f, 1.0f);
            const float g = std::clamp(spec.tint_g * ndotl + rim, 0.0f, 1.0f);
            const float b = std::clamp(spec.tint_b * ndotl + rim, 0.0f, 1.0f);
            const float edge_aa = std::clamp((radius - dist) * 1.5f, 0.0f, 1.0f);

            const size_t i = (static_cast<size_t>(y) * kItemIconSize + x) * 4u;
            out_rgba[i + 0] = static_cast<uint8_t>(std::lround(r * 255.0f));
            out_rgba[i + 1] = static_cast<uint8_t>(std::lround(g * 255.0f));
            out_rgba[i + 2] = static_cast<uint8_t>(std::lround(b * 255.0f));
            out_rgba[i + 3] = static_cast<uint8_t>(std::lround(edge_aa * 255.0f));
        }
    }
}

void blit_icon(std::vector<uint8_t>& atlas,
               uint32_t atlas_w,
               const std::vector<uint8_t>& icon,
               uint32_t dst_x,
               uint32_t dst_y) {
    for (uint32_t y = 0; y < kItemIconSize; ++y) {
        const size_t src_off = static_cast<size_t>(y) * kItemIconSize * 4u;
        const size_t dst_off = (static_cast<size_t>(dst_y + y) * atlas_w + dst_x) * 4u;
        std::copy_n(icon.data() + src_off, kItemIconSize * 4u, atlas.data() + dst_off);
    }
}

}  // namespace

BakeStage make_icon_bake_stage(std::vector<ItemIconSpec> items) {
    return BakeStage{
        "icons",
        [items = std::move(items)](const std::filesystem::path& rom_cache_dir,
                                   const std::function<void(uint32_t, uint32_t)>& report) -> bool {
            const std::filesystem::path icons_dir = rom_cache_dir / "icons";
            std::error_code ec;
            std::filesystem::create_directories(icons_dir, ec);
            if (ec) return false;

            const uint32_t count = static_cast<uint32_t>(items.size());
            if (count == 0) {
                report(0, 0);
                return true;
            }

            const uint32_t cols = std::max(1u, static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(count)))));
            const uint32_t rows = (count + cols - 1u) / cols;
            const uint32_t atlas_w = cols * kItemIconSize;
            const uint32_t atlas_h = rows * kItemIconSize;

            std::vector<uint8_t> atlas(static_cast<size_t>(atlas_w) * atlas_h * 4u, 0u);
            std::vector<uint8_t> tile;
            std::vector<IconAtlasRect> rects;
            rects.reserve(count);

            for (uint32_t i = 0; i < count; ++i) {
                const auto& spec = items[i];
                const size_t expected_bytes = static_cast<size_t>(kItemIconSize) * kItemIconSize * 4u;
                if (spec.rendered_rgba8.size() == expected_bytes) {
                    tile = spec.rendered_rgba8;
                } else {
                    render_fallback_lit_icon(spec, tile);
                }

                const uint32_t dst_x = (i % cols) * kItemIconSize;
                const uint32_t dst_y = (i / cols) * kItemIconSize;
                blit_icon(atlas, atlas_w, tile, dst_x, dst_y);
                rects.push_back(IconAtlasRect{spec.item_id, dst_x, dst_y, kItemIconSize, kItemIconSize});
                report(i + 1u, count);
            }

            // Write binary atlas file.
            {
                std::ofstream out(icons_dir / kIconAtlasFilename, std::ios::binary | std::ios::trunc);
                if (!out.is_open()) return false;
                const uint32_t header[4] = {kAtlasMagic, atlas_w, atlas_h, count};
                out.write(reinterpret_cast<const char*>(header), sizeof(header));
                out.write(reinterpret_cast<const char*>(atlas.data()), static_cast<std::streamsize>(atlas.size()));
                out.flush();
                if (!out.good()) return false;
            }

            // Write JSON metadata manifest (simple key lines for zero-dep parsing).
            {
                std::ofstream meta(icons_dir / kIconManifestFilename, std::ios::trunc);
                if (!meta.is_open()) return false;
                meta << "{\n  \"icon_size\": " << kItemIconSize << ",\n  \"icons\": [\n";
                for (size_t i = 0; i < rects.size(); ++i) {
                    const auto& r = rects[i];
                    meta << "    {\"item_id\": " << r.item_id
                         << ", \"x\": " << r.x
                         << ", \"y\": " << r.y
                         << ", \"w\": " << r.w
                         << ", \"h\": " << r.h << "}"
                         << (i + 1 < rects.size() ? "," : "") << "\n";
                }
                meta << "  ]\n}\n";
                meta.flush();
                if (!meta.good()) return false;
            }

            return true;
        },
    };
}

bool load_icon_atlas(const std::filesystem::path& icons_dir, IconAtlas& out_atlas) {
    out_atlas = IconAtlas{};

    std::ifstream in(icons_dir / kIconAtlasFilename, std::ios::binary);
    if (!in.is_open()) return false;
    uint32_t header[4] = {};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in.good() || header[0] != kAtlasMagic || header[1] == 0 || header[2] == 0) return false;
    if (header[1] > 16384u || header[2] > 16384u) return false;  // (a damaged file: no huge allocation)

    const size_t bytes = static_cast<size_t>(header[1]) * header[2] * 4u;
    out_atlas.rgba8.resize(bytes);
    in.read(reinterpret_cast<char*>(out_atlas.rgba8.data()), static_cast<std::streamsize>(bytes));
    if (!in.good()) {
        out_atlas = IconAtlas{};
        return false;
    }
    out_atlas.width = header[1];
    out_atlas.height = header[2];

    // Parse item rect list.
    std::ifstream meta(icons_dir / kIconManifestFilename);
    if (meta.is_open()) {
        std::string line;
        while (std::getline(meta, line)) {
            auto parse_field = [&](const char* key, uint32_t& dst) -> bool {
                const size_t pos = line.find(key);
                if (pos == std::string::npos) return false;
                const size_t colon = line.find(':', pos);
                if (colon == std::string::npos) return false;
                dst = static_cast<uint32_t>(std::strtoul(line.c_str() + colon + 1, nullptr, 10));
                return true;
            };
            IconAtlasRect r{};
            if (parse_field("\"item_id\"", r.item_id) &&
                parse_field("\"x\"", r.x) &&
                parse_field("\"y\"", r.y) &&
                parse_field("\"w\"", r.w) &&
                parse_field("\"h\"", r.h) && r.w <= out_atlas.width && r.h <= out_atlas.height &&
                r.x <= out_atlas.width - r.w && r.y <= out_atlas.height - r.h) {
                out_atlas.rects[r.item_id] = r;
            }
        }
    }

    return true;
}

}  // namespace ntr::remaster
