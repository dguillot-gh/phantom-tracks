// Flex Font: optional smooth SDF glyph rendering for DS NFTR bitmap fonts (Phase 4).
// Strictly preserves original glyph advance widths, kerning, and line-wrap metrics so
// dialogue boxes never overflow or clip.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ntr::remaster {

struct NftrGlyph {
    uint32_t codepoint = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    int32_t advance_width = 0;  // Original DS metric (preserved identically)
    int32_t bearing_x = 0;      // Original DS metric (preserved identically)
    int32_t bearing_y = 0;      // Original DS metric (preserved identically)
    int32_t kerning = 0;        // Original DS metric (preserved identically)
    std::vector<uint8_t> bitmap; // width * height coverage bytes (0..255)
};

struct FlexFontGlyph {
    uint32_t codepoint = 0;
    uint32_t sdf_width = 0;
    uint32_t sdf_height = 0;
    // Exact original NFTR metrics preserved verbatim.
    int32_t advance_width = 0;
    int32_t bearing_x = 0;
    int32_t bearing_y = 0;
    int32_t kerning = 0;
    std::vector<uint8_t> sdf_alpha;  // Smooth signed distance field (128 = edge)
};

class FlexFont {
public:
    // Default OFF (false): Classic bitmap font used with 0.0 ms overhead.
    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    bool enabled() const noexcept { return enabled_; }

    // Converts a DS NFTR bitmap glyph into a smooth SDF glyph while keeping advance/kerning/bearing
    // metrics strictly identical.
    static FlexFontGlyph buildSdfGlyph(const NftrGlyph& src, uint32_t scale = 2, float spread = 3.0f);

    void registerGlyph(const NftrGlyph& src, uint32_t scale = 2, float spread = 3.0f);
    const FlexFontGlyph* findGlyph(uint32_t codepoint) const;

    // Measures line width using preserved original advance/kerning metrics.
    int32_t measureLineWidth(const std::vector<uint32_t>& codepoints) const;

    void clear();
    size_t size() const noexcept { return glyphs_.size(); }

private:
    bool enabled_ = false;
    std::unordered_map<uint32_t, FlexFontGlyph> glyphs_;
};

}  // namespace ntr::remaster
