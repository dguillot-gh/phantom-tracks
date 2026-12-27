// Implementation of Flex Font SDF glyph converter (Phase 4).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "flex_font.hpp"

#include <algorithm>
#include <cmath>

namespace ntr::remaster {

FlexFontGlyph FlexFont::buildSdfGlyph(const NftrGlyph& src, uint32_t scale, float spread) {
    FlexFontGlyph out{};
    out.codepoint = src.codepoint;
    // Strictly preserve original DS NFTR layout metrics so dialogue boxes never overflow.
    out.advance_width = src.advance_width;
    out.bearing_x = src.bearing_x;
    out.bearing_y = src.bearing_y;
    out.kerning = src.kerning;

    const uint32_t s = std::max(1u, scale);
    const float safe_spread = std::max(0.5f, spread);
    out.sdf_width = src.width * s;
    out.sdf_height = src.height * s;

    if (out.sdf_width == 0 || out.sdf_height == 0 ||
        src.bitmap.size() < static_cast<size_t>(src.width) * src.height) {
        return out;
    }

    out.sdf_alpha.assign(static_cast<size_t>(out.sdf_width) * out.sdf_height, 0u);

    auto is_inside = [&](int sx, int sy) -> bool {
        if (sx < 0 || sy < 0 || sx >= static_cast<int>(src.width) || sy >= static_cast<int>(src.height)) {
            return false;
        }
        return src.bitmap[static_cast<size_t>(sy) * src.width + static_cast<size_t>(sx)] >= 128u;
    };

    const int search_r = std::max(1, static_cast<int>(std::ceil(safe_spread)));
    for (uint32_t y = 0; y < out.sdf_height; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(s) - 0.5f;
        const int cy = static_cast<int>(std::lround(fy));
        for (uint32_t x = 0; x < out.sdf_width; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(s) - 0.5f;
            const int cx = static_cast<int>(std::lround(fx));
            const bool inside = is_inside(cx, cy);

            float min_dist_sq = safe_spread * safe_spread;
            for (int ny = cy - search_r; ny <= cy + search_r; ++ny) {
                for (int nx = cx - search_r; nx <= cx + search_r; ++nx) {
                    if (is_inside(nx, ny) != inside) {
                        const float dx = static_cast<float>(nx) - fx;
                        const float dy = static_cast<float>(ny) - fy;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 < min_dist_sq) {
                            min_dist_sq = d2;
                        }
                    }
                }
            }

            const float dist = std::sqrt(min_dist_sq);
            const float signed_d = inside ? dist : -dist;
            const float normalized = std::clamp(0.5f + signed_d / (2.0f * safe_spread), 0.0f, 1.0f);
            out.sdf_alpha[static_cast<size_t>(y) * out.sdf_width + x] =
                static_cast<uint8_t>(std::lround(normalized * 255.0f));
        }
    }

    return out;
}

void FlexFont::registerGlyph(const NftrGlyph& src, uint32_t scale, float spread) {
    glyphs_[src.codepoint] = buildSdfGlyph(src, scale, spread);
}

const FlexFontGlyph* FlexFont::findGlyph(uint32_t codepoint) const {
    if (!enabled_) return nullptr;
    auto it = glyphs_.find(codepoint);
    return (it != glyphs_.end()) ? &it->second : nullptr;
}

int32_t FlexFont::measureLineWidth(const std::vector<uint32_t>& codepoints) const {
    int32_t width = 0;
    for (uint32_t cp : codepoints) {
        auto it = glyphs_.find(cp);
        if (it != glyphs_.end()) {
            width += it->second.advance_width + it->second.kerning;
        }
    }
    return width;
}

void FlexFont::clear() {
    glyphs_.clear();
}

}  // namespace ntr::remaster
