#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include "ph_text.hpp"
#include "ph_hook_addresses.hpp"
#include "ph_text_layout.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <fstream>
#elif defined(__ANDROID__)
#include <fstream>
#include <memory>
#include <new>
#endif
#include <cstdio>

#include "button_icons.hpp"
#include "hd_cover.hpp"
#include "ntr/recomp.h"

namespace ph {
namespace {

const hook_addresses::Addresses* g_addresses = &hook_addresses::kUsa;
constexpr uint32_t kDispCntA = 0x04000000u;
constexpr uint32_t kDispCntB = 0x04001000u;
constexpr uint32_t kMasterBrightA = 0x0400006Cu;
constexpr uint32_t kMasterBrightB = 0x0400106Cu;
constexpr uint32_t kPowCnt1 = 0x04000304u;
constexpr uint32_t kObjPalA = 0x05000200u;
constexpr uint32_t kObjPalB = 0x05000600u;

// RecordedGlyph::color_idx bit: written with HD text off, so the DS drew it - never drawn in HD too (text_lines
// only). (A bit of a field, not a field of its own: the struct is kept in save states as it is.)
constexpr uint8_t kDsDrawn = 0x80;
// The first letter after a symbol the DS draws itself (on its row): the HD layout goes on from its DS place.
constexpr uint8_t kAfterKept = 0x40;

struct RecordedGlyph {
    uint16_t codepoint = 0;
    int16_t x = 0;          // local canvas X (after NFTR left bearing)
    int16_t y = 0;          // local canvas Y (cell top)
    uint8_t cell_h = 16;
    uint8_t baseline = 14;
    uint8_t glyph_w = 8;
    int8_t char_w = 8;
    int8_t left = 0;        // the NFTR left bearing in x (x - left: the pen), for the HD layout
    uint8_t color_idx = 1;  // `cl` argument passed to NNS_G2dCharCanvasDrawChar (low 4 bits), kDsDrawn
    uint8_t bpp = 2;
};

struct ObjCanvas {
    std::vector<RecordedGlyph> glyphs;
    bool needs_original = false;
    int16_t kept_y = -1;  // the row of the last symbol left to the DS (the next letter there is kAfterKept), or -1
};

struct PendingEntry {
    HdGlyph glyph;
    uint8_t pal_idx = 15;
    uint8_t solid_color_idx = 3;
};

std::atomic<bool> g_enabled{false};
std::atomic<bool> g_subtitles{false};  // Top text on touch: record the DS's letters too (set_hd_text_enabled)
std::atomic<bool> g_paused{false};       // (set_hd_text_paused)
std::atomic<bool> g_ptbr_remap{false};
std::atomic<bool> g_dual_3d{false};      // two-screen 3D: engine B's text is not shown (set_dual_screen_3d)

uint16_t remap_codepoint(uint16_t ccode) {
    if (!g_ptbr_remap.load(std::memory_order_relaxed)) return ccode;
    // PT-BR translation patches overwrite the unused umlaut slots in the NFTR font with tilde vowels.
    switch (ccode) {
        case 0x00C4u: return 0x00C3u;  // Ä -> Ã
        case 0x00D6u: return 0x00D5u;  // Ö -> Õ
        case 0x00E4u: return 0x00E3u;  // ä -> ã
        case 0x00F6u: return 0x00F5u;  // ö -> õ
        default: return ccode;
    }
}
std::mutex g_mutex;
std::unordered_map<uint32_t, ObjCanvas> g_canvases;
std::vector<PendingEntry> g_pending[2];  // indexed by 2D engine (0 = A, 1 = B)
// The words follow their sprites (hd_text_frame): the game flushes at the vertical blank, the sprites go to the OAM right
// after, and to the screen with the picture that comes next.
std::vector<PendingEntry> g_flushed[2];  // the last flush's
std::vector<HdGlyph> g_next[2];  // the letters of the next picture
std::vector<HdGlyph> g_visible[2];       // indexed by screen layer (0 = top, 1 = bottom)
std::vector<TextBox> g_box_pending[2];   // the text boxes drawn this frame, by 2D engine
std::vector<TextBox> g_box_visible[2];   // ... as shown, by screen layer
std::vector<TextBox> g_line_pending[2];  // the lines of text in them, by 2D engine (text_lines)
std::vector<TextBox> g_line_visible[2];  // ... as shown, by screen layer
std::atomic<bool> g_objs_on{false};        // set_touch_objs
std::vector<ntr::ObjRect> g_obj_visible[2];  // the sprites shown, by screen layer (touch_objs) ...
uint32_t g_obj_seq[2] = {0, 0};              // ... and their snapshot's number
TextBox g_top_bubble{0, 0, 0, 0};            // the top screen's speech bubble, empty when none (top_speech_bubble)
std::atomic<bool> g_leave_out{false};        // set_message_left_out
bool g_left_out_pending[2] = {};             // a message not drawn this frame, by 2D engine ...
bool g_left_out = false;                     // ... and on the top screen as shown (message_left_out)

// The HD dialogue's font (RocknRoll One, #271).
stbtt_fontinfo g_font{};
std::atomic<int> g_font_state{0};  // 0 uninit, 1 ready, -1 failed
std::mutex g_font_init_mutex;

// Only use the OS installation, never a font supplied by a ROM or working directory.
// The memory must outlive the atlas: stbtt_fontinfo points into the file.
const stbtt_fontinfo* korean_font() {
#ifdef _WIN32
    static const stbtt_fontinfo* const face = []() -> const stbtt_fontinfo* {
        wchar_t dir[MAX_PATH];
        const UINT n = GetSystemWindowsDirectoryW(dir, MAX_PATH);
        if (!n || n >= MAX_PATH) return nullptr;
        std::ifstream file(std::filesystem::path(dir) / L"Fonts" / L"malgun.ttf", std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        if (size < 1024 || size > 64 * 1024 * 1024) return nullptr;
        static std::vector<unsigned char> bytes(static_cast<size_t>(size));
        if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)) return nullptr;
        static stbtt_fontinfo info{};
        if (!stbtt_InitFont(&info, bytes.data(), 0)) return nullptr;
        // Reject a partial face before any letter in a mixed line is intercepted.
        for (int cp = 0xAC00; cp <= 0xD7A3; ++cp)
            if (!stbtt_FindGlyphIndex(&info, cp)) return nullptr;
        return &info;
    }();
    return face;
#elif defined(__ANDROID__)
    static const stbtt_fontinfo* const face = []() -> const stbtt_fontinfo* {
        // System image only. No external storage, ROM paths or bundled font.
        static std::unique_ptr<unsigned char[]> bytes;
        static stbtt_fontinfo info{};
        constexpr const char* paths[] = {
            "/system/fonts/NotoSansKR-Regular.ttf",
            "/system/fonts/NotoSansCJKkr-Regular.otf",
            "/system/fonts/NotoSansCJK-Regular.ttc",
            // Some Android images ship Sans as CFF2, but Serif still uses CFF.
            "/system/fonts/NotoSerifCJK-Regular.ttc",
            "/system/fonts/NanumGothic.ttf",
        };
        for (const char* path : paths) {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            const std::streamoff size = file.tellg();
            if (size < 1024 || size > 64 * 1024 * 1024) continue;
            bytes.reset(new (std::nothrow) unsigned char[static_cast<size_t>(size)]);
            if (!bytes || !file.seekg(0).read(reinterpret_cast<char*>(bytes.get()), size)) continue;
            const int count = stbtt_GetNumberOfFonts(bytes.get());
            if (count < 1 || count > 32) continue;
            for (int i = 0; i < count; ++i) {
                const int offset = stbtt_GetFontOffsetForIndex(bytes.get(), i);
                stbtt_fontinfo candidate{};
                if (offset < 0 || offset > size - 12 || !stbtt_InitFont(&candidate, bytes.get(), offset)) continue;
                // CJK faces can share all Hangul codepoints. Match the KR PostScript name.
                if (count > 1) {
                    int length = 0;
                    const char* name = stbtt_GetFontNameString(&candidate, &length, 3, 1, 0x409, 6);
                    constexpr char sans[] = "NotoSansCJKkr-Regular";
                    constexpr char serif[] = "NotoSerifCJKkr-Regular";
                    if (!name || (!stbtt_CompareUTF8toUTF16_bigendian(sans, sizeof(sans) - 1, name, length) &&
                                  !stbtt_CompareUTF8toUTF16_bigendian(serif, sizeof(serif) - 1, name, length))) continue;
                }
                int cp = 0xAC00;
                while (cp <= 0xD7A3 && stbtt_FindGlyphIndex(&candidate, cp)) ++cp;
                if (cp <= 0xD7A3 || !stbtt_FindGlyphIndex(&candidate, ' ')) continue;
                // Probe cap-height reference, Hangul and the two remapped punctuation marks.
                const float scale = stbtt_ScaleForPixelHeight(&candidate, 48.0f);
                bool usable = true;
                for (int ch : {72, 0xAC00, 0xD55C, 0xD7A3, 0x00B7, 0xFF5E}) {
                    int w = 0, h = 0;
                    if (!stbtt_FindGlyphIndex(&candidate, ch)) { usable = false; break; }
                    auto* bitmap = stbtt_GetCodepointBitmap(&candidate, scale, scale, ch, &w, &h, nullptr, nullptr);
                    usable = bitmap && w > 0 && h > 0 && std::any_of(bitmap, bitmap + w * h, [](unsigned char v) { return v != 0; });
                    if (bitmap) stbtt_FreeBitmap(bitmap, nullptr);
                    if (!usable) break;
                }
                if (!usable) continue;
                info = candidate;
                std::fprintf(stderr, "text: AZEK Android system font %s face %d\n", path, i);
                return &info;
            }
        }
        bytes.reset();
        return nullptr;
    }();
    return face;
#else
    return nullptr;
#endif
}

std::atomic<bool> g_original_text{false};

// Called with g_mutex held. A missing symbol should affect only its dialogue,
// not force the two-screen layout for the rest of the game.
void clear_original(ObjCanvas& canvas) {
    canvas.kept_y = -1;
    if (!canvas.needs_original) return;
    canvas.needs_original = false;
    for (const auto& entry : g_canvases)
        if (entry.second.needs_original) return;
    g_original_text.store(g_addresses == &hook_addresses::kKorea && !korean_font());
}

const stbtt_fontinfo* ensure_font() {
    if (g_addresses == &hook_addresses::kKorea) return korean_font();
    int st = g_font_state.load(std::memory_order_acquire);
    if (st == 1) return &g_font;
    if (st == -1) return nullptr;
    std::lock_guard<std::mutex> lock(g_font_init_mutex);
    st = g_font_state.load(std::memory_order_relaxed);
    if (st == 1) return &g_font;
    if (st == -1) return nullptr;
    const int offset = stbtt_GetFontOffsetForIndex(kHdTextFontData, 0);
    if (offset >= 0 && stbtt_InitFont(&g_font, kHdTextFontData, offset)) {
        g_font_state.store(1, std::memory_order_release);
        return &g_font;
    }
    g_font_state.store(-1, std::memory_order_release);
    return nullptr;
}

// The menu's font (Inter Bold): the in-game menu and the screens' labels keep it.
stbtt_fontinfo g_ui_font{};
std::atomic<int> g_ui_font_state{0};  // 0 uninit, 1 ready, -1 failed
std::mutex g_ui_font_init_mutex;

const stbtt_fontinfo* ensure_ui_font() {
    int st = g_ui_font_state.load(std::memory_order_acquire);
    if (st == 1) return &g_ui_font;
    if (st == -1) return nullptr;
    std::lock_guard<std::mutex> lock(g_ui_font_init_mutex);
    st = g_ui_font_state.load(std::memory_order_relaxed);
    if (st == 1) return &g_ui_font;
    if (st == -1) return nullptr;
    const int offset = stbtt_GetFontOffsetForIndex(kHdFontData, 0);
    if (offset >= 0 && stbtt_InitFont(&g_ui_font, kHdFontData, offset)) {
        g_ui_font_state.store(1, std::memory_order_release);
        return &g_ui_font;
    }
    g_ui_font_state.store(-1, std::memory_order_release);
    return nullptr;
}

bool valid_main_ram(uint32_t addr) {
    return addr >= 0x02000000u && addr < 0x02400000u;
}

struct NftrMetrics {
    int8_t left = 0;
    uint8_t glyph_w = 0;
    int8_t char_w = 0;
    uint8_t cell_h = 16;
    uint8_t baseline = 14;
    uint8_t bpp = 2;
    uint8_t flags = 0;
};

bool lookup_nftr_metrics(NtrCpu* c, uint32_t pFont, uint16_t ccode, NftrMetrics& out) {
    if (!valid_main_ram(pFont)) return false;
    const uint32_t finf = ntr_rd32(c, pFont);
    if (!valid_main_ram(finf)) return false;
    const uint32_t cglp = ntr_rd32(c, finf + 8u);
    const uint32_t cwdh = ntr_rd32(c, finf + 12u);
    const uint32_t cmap = ntr_rd32(c, finf + 16u);
    if (!valid_main_ram(cglp)) return false;

    out.cell_h = ntr_rd8(c, cglp + 1u);
    out.baseline = ntr_rd8(c, cglp + 4u);
    out.bpp = ntr_rd8(c, cglp + 6u);
    out.flags = ntr_rd8(c, cglp + 7u);

    // 1. Resolve glyph index via CMAP chain (matches NNS_G2dFontFindGlyphIndex at 0x02023EA4).
    uint16_t glyph_idx = 0xFFFFu;
    uint32_t p = cmap;
    for (int iter = 0; iter < 64 && valid_main_ram(p); ++iter) {
        const uint16_t c0 = ntr_rd16(c, p + 0u);
        const uint16_t c1 = ntr_rd16(c, p + 2u);
        if (ccode >= c0 && ccode <= c1) {
            const uint16_t map_type = ntr_rd16(c, p + 4u);
            if (map_type == 0) {
                glyph_idx = uint16_t(ntr_rd16(c, p + 12u) + (ccode - c0));
                break;
            } else if (map_type == 1) {
                glyph_idx = ntr_rd16(c, p + 12u + 2u * uint32_t(ccode - c0));
                break;
            } else if (map_type == 2) {
                const uint16_t count = ntr_rd16(c, p + 12u);
                int lo = 0, hi = int(count) - 1;
                while (lo <= hi) {
                    const int mid = (lo + hi) >> 1;
                    const uint32_t entry = p + 14u + 4u * uint32_t(mid);
                    const uint16_t code = ntr_rd16(c, entry);
                    if (code == ccode) {
                        glyph_idx = ntr_rd16(c, entry + 2u);
                        break;
                    } else if (code < ccode) {
                        lo = mid + 1;
                    } else {
                        hi = mid - 1;
                    }
                }
                break;
            }
        }
        p = ntr_rd32(c, p + 8u);
    }
    if (glyph_idx == 0xFFFFu) glyph_idx = ntr_rd16(c, finf + 2u);  // alterCharIndex

    // 2. Resolve widths via CWDH chain (matches NNS_G2dFontGetCharWidthsFromIndex at 0x02023EEC).
    bool found_w = false;
    p = cwdh;
    for (int iter = 0; iter < 64 && valid_main_ram(p); ++iter) {
        const uint16_t i0 = ntr_rd16(c, p + 0u);
        const uint16_t i1 = ntr_rd16(c, p + 2u);
        if (glyph_idx >= i0 && glyph_idx <= i1) {
            const uint32_t off = p + 8u + 3u * uint32_t(glyph_idx - i0);
            out.left = static_cast<int8_t>(ntr_rd8(c, off + 0u));
            out.glyph_w = ntr_rd8(c, off + 1u);
            out.char_w = static_cast<int8_t>(ntr_rd8(c, off + 2u));
            found_w = true;
            break;
        }
        p = ntr_rd32(c, p + 4u);
    }
    if (!found_w) {
        out.left = static_cast<int8_t>(ntr_rd8(c, finf + 4u));
        out.glyph_w = ntr_rd8(c, finf + 5u);
        out.char_w = static_cast<int8_t>(ntr_rd8(c, finf + 6u));
    }
    return true;
}

uint32_t rgb555_to_argb(uint16_t c15, uint8_t bright_mode, uint8_t bright_factor) {
    int r = int(c15 & 0x1Fu);
    int g = int((c15 >> 5) & 0x1Fu);
    int b = int((c15 >> 10) & 0x1Fu);
    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    const int f = std::min(int(bright_factor), 16);
    if (bright_mode == 1 && f > 0) {  // fade to white
        r += ((255 - r) * f) / 16;
        g += ((255 - g) * f) / 16;
        b += ((255 - b) * f) / 16;
    } else if (bright_mode == 2 && f > 0) {  // fade to black
        r -= (r * f) / 16;
        g -= (g * f) / 16;
        b -= (b * f) / 16;
    }
    return 0xFF000000u | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
}

using Read16 = std::function<uint16_t(uint32_t)>;

// Word lists into the letters to draw: in the colours their palette has now, less what the DS hides of them.
void resolve_text(const Read16& rd16, int engine, uint32_t dispcnt, const std::vector<PendingEntry>& glyphs,
                  std::vector<HdGlyph>& out) {
    if (glyphs.empty()) return;
    const uint16_t mb = rd16(engine == 0 ? kMasterBrightA : kMasterBrightB);
    const uint32_t pal_ram = engine == 0 ? kObjPalA : kObjPalB;
    out.reserve(out.size() + glyphs.size());
    const ntr::ObjCover<Read16> cover(rd16, engine, dispcnt);
    for (size_t i = 0; i < glyphs.size();) {
        const PendingEntry& box = glyphs[i];
        const size_t from = out.size();
        for (; i < glyphs.size() && glyphs[i].pal_idx == box.pal_idx && glyphs[i].glyph.box_x0 == box.glyph.box_x0 &&
               glyphs[i].glyph.box_y0 == box.glyph.box_y0; i++) {
            const PendingEntry& e = glyphs[i];
            HdGlyph g = e.glyph;
            const uint16_t c15 = rd16(pal_ram + uint32_t(e.pal_idx) * 32u + uint32_t(e.solid_color_idx) * 2u);
            g.argb = rgb555_to_argb(c15, uint8_t((mb >> 14) & 3u), uint8_t(mb & 0x1Fu));
            out.push_back(g);
        }
        if (!cover.cut(out.data() + from, out.data() + out.size(), box.pal_idx)) out.resize(from);
    }
}

bool is_whitespace(uint16_t cp) {
    return cp == 0x0020u || cp == 0x00A0u || cp == 0x3000u;
}

}  // namespace

void set_text_release(Release release) {
    if (const auto* addresses = hook_addresses::for_runtime(release)) g_addresses = addresses;
    const bool original = release == Release::Korea && !korean_font();
    g_original_text.store(original);
    if (release == Release::Korea)
        std::fprintf(stderr, "text: AZEK %s\n", original ? "using original DS text (no Korean font)" : "using system Korean font");
}

bool needs_original_text() { return g_original_text.load(std::memory_order_relaxed); }

bool name_entry_visible() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return name_entry(g_visible[0]);
}

void set_hd_text_enabled(bool enabled, bool subtitles) {
    g_enabled.store(enabled, std::memory_order_relaxed);
    g_subtitles.store(subtitles, std::memory_order_relaxed);
}

bool subtitles_recorded() {
    return g_subtitles.load(std::memory_order_relaxed) && !g_paused.load(std::memory_order_relaxed) && !needs_original_text();
}

static bool can_present_text() {
    return !g_paused.load(std::memory_order_relaxed) &&
           (g_addresses != &hook_addresses::kKorea || korean_font());
}

bool hd_text_enabled() {
    return g_enabled.load(std::memory_order_relaxed) && can_present_text();
}

void set_hd_text_paused(bool paused) { g_paused.store(paused, std::memory_order_relaxed); }

void set_dual_screen_3d(bool on) { g_dual_3d.store(on, std::memory_order_relaxed); }

void set_ptbr_glyph_remap(bool enabled) {
    g_ptbr_remap.store(enabled, std::memory_order_relaxed);
}

const stbtt_fontinfo* hd_font_info() {
    return ensure_font();
}

void hd_text_reset() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_original_text.store(g_addresses == &hook_addresses::kKorea && !korean_font());
    g_canvases.clear();
    g_pending[0].clear();
    g_pending[1].clear();
    for (int e = 0; e < 2; e++) g_flushed[e] = {}, g_next[e].clear();
    g_visible[0].clear();
    g_visible[1].clear();
    g_obj_visible[0].clear();
    g_obj_visible[1].clear();
    g_top_bubble = {0, 0, 0, 0};
    g_left_out_pending[0] = g_left_out_pending[1] = g_left_out = false;
}

namespace {
constexpr uint32_t kHdStateMagic = 0x31544850u;  // "PHT1"
constexpr uint32_t kFallbackMagic = 0x31464850u;  // "PHF1"
}

std::vector<uint8_t> hd_text_save() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<uint8_t> out;
    auto put = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    const uint32_t head[3] = {kHdStateMagic, uint32_t(sizeof(RecordedGlyph)), uint32_t(g_canvases.size())};
    put(head, sizeof head);
    uint32_t fallback_count = 0;
    for (const auto& [addr, canvas] : g_canvases) {
        const uint32_t h2[2] = {addr, uint32_t(canvas.glyphs.size())};
        put(h2, sizeof h2);
        if (!canvas.glyphs.empty()) put(canvas.glyphs.data(), canvas.glyphs.size() * sizeof(RecordedGlyph));
        if (canvas.needs_original || canvas.kept_y != -1) ++fallback_count;
    }
    // Old readers stop after the canvas list. Leave ordinary PHT1 files unchanged.
    if (fallback_count) {
        const uint32_t extra[2] = {kFallbackMagic, fallback_count};
        put(extra, sizeof extra);
        for (const auto& [addr, canvas] : g_canvases) {
            if (!canvas.needs_original && canvas.kept_y == -1) continue;
            const uint16_t original = canvas.needs_original;
            put(&addr, sizeof addr);
            put(&original, sizeof original);
            put(&canvas.kept_y, sizeof canvas.kept_y);
        }
    }
    return out;
}

bool hd_text_restore(const std::vector<uint8_t>& data) {
    size_t at = 0;
    auto get = [&](void* p, size_t n) {
        if (at + n > data.size()) return false;
        std::memcpy(p, data.data() + at, n);
        at += n;
        return true;
    };
    uint32_t head[3];
    if (!get(head, sizeof head) || head[0] != kHdStateMagic || head[1] != sizeof(RecordedGlyph)) return false;
    std::unordered_map<uint32_t, ObjCanvas> canvases;
    for (uint32_t i = 0; i < head[2]; i++) {
        uint32_t h2[2];
        if (!get(h2, sizeof h2) || h2[1] > 4096) return false;
        ObjCanvas& c = canvases[h2[0]];
        c.glyphs.resize(h2[1]);
        if (h2[1] && !get(c.glyphs.data(), h2[1] * sizeof(RecordedGlyph))) return false;
    }
    bool needs_original = false;
    if (at < data.size()) {
        uint32_t extra[2];
        if (!get(extra, sizeof extra) || extra[0] != kFallbackMagic || extra[1] > canvases.size()) return false;
        for (uint32_t i = 0; i < extra[1]; ++i) {
            uint32_t addr;
            uint16_t original;
            int16_t row;
            if (!get(&addr, sizeof addr) || !get(&original, sizeof original) || !get(&row, sizeof row)) return false;
            auto it = canvases.find(addr);
            if (it == canvases.end() || original > 1 || (!original && row == -1)) return false;
            auto& canvas = it->second;
            if (canvas.needs_original || canvas.kept_y != -1) return false;
            canvas.needs_original = original != 0;
            canvas.kept_y = row;
            needs_original |= canvas.needs_original;
        }
        if (at != data.size()) return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_canvases = std::move(canvases);
    g_original_text.store(needs_original || (g_addresses == &hook_addresses::kKorea && !korean_font()));
    g_pending[0].clear();
    g_pending[1].clear();
    for (int e = 0; e < 2; e++) g_flushed[e] = {}, g_next[e].clear();
    return true;
}

void hd_text_frame(const std::function<uint16_t(uint32_t)>& video16, const ntr::Frame& frame, bool a_on_top) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_dual_3d.load(std::memory_order_relaxed)) {  // (there each flush's words are shown at once: ph_text_oam_flush)
        for (int e = 0; e < 2; e++) g_flushed[e] = {}, g_next[e].clear();
        return;
    }
    g_visible[0].clear(), g_visible[1].clear();
    for (int e = 0; e < 2; e++) {
        // This picture's, as they were worked out when its sprites came...
        const uint16_t mb = frame.master_bright[e];
        const bool dark = (mb >> 14 & 3u) != 0 && (mb & 0x1Fu) >= 16;
        if ((frame.dispcnt[e] & (1u << 12)) && !dark) g_visible[(e == 0) == a_on_top ? 0 : 1].swap(g_next[e]);
        // ...and the next one's: its sprites, colours and patterns are in place now. (The flushed words are kept: a game
        // that draws every second frame shows its sprites, and these, twice.)
        g_next[e].clear();
        const uint32_t regs = e == 0 ? 0x04000000u : 0x04001000u;
        resolve_text(video16, e, video16(regs) | uint32_t(video16(regs + 2)) << 16, g_flushed[e], g_next[e]);
    }
}

void text_boxes(int layer, std::vector<TextBox>& out) {
    out.clear();
    if (layer < 0 || layer > 1) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    out = g_box_visible[layer];
}

bool top_speech_bubble(TextBox& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    out = g_top_bubble;
    return out.x1 > out.x0;
}

void set_message_left_out(bool on) { g_leave_out.store(on, std::memory_order_relaxed); }

bool message_left_out() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_left_out;
}

void set_touch_objs(bool on) {
    if (g_objs_on.exchange(on) == on || on) return;
    std::lock_guard<std::mutex> lock(g_mutex);  // (off: nothing kept that a later look could take as now)
    g_obj_visible[0].clear(), g_obj_visible[1].clear();
}

void touch_objs(int layer, std::vector<ntr::ObjRect>& out, uint32_t& seq) {
    out.clear();
    seq = 0;
    if (layer < 0 || layer > 1) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    out = g_obj_visible[layer];
    seq = g_obj_seq[layer];
}

void text_lines(int layer, std::vector<TextBox>& out) {
    out.clear();
    if (layer < 0 || layer > 1) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    out = g_line_visible[layer];
}

void hd_text_draw_list(int layer, std::vector<HdGlyph>& out) {
    out.clear();
    if (layer < 0 || layer > 1) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    out = g_visible[layer];
}

}  // namespace ph

// Phantom Hourglass's HD text for the engine's presenter (hd_text.hpp).
namespace ntr::game {
void hd_text_draw_list(int layer, std::vector<HdGlyph>& out) { ph::hd_text_draw_list(layer, out); }
void text_boxes(int layer, std::vector<TextBox>& out) {
    std::vector<ph::TextBox> boxes;
    if (ph::needs_original_text()) { out.clear(); return; }
    ph::text_boxes(layer, boxes);
    out.clear();
    out.reserve(boxes.size());
    for (const auto& b : boxes) out.push_back({b.x0, b.y0, b.x1, b.y1});
}
bool top_speech_bubble(TextBox& out) {
    if (ph::needs_original_text()) return false;
    ph::TextBox b;
    if (!ph::top_speech_bubble(b)) return false;
    out = {b.x0, b.y0, b.x1, b.y1};
    return true;
}
const stbtt_fontinfo* hd_font_info() { return ph::hd_font_info(); }
const stbtt_fontinfo* ui_font_info() { return ph::ensure_ui_font(); }
}  // namespace ntr::game

// Main 0x0203DCB8 (before): UnkStruct_0203dae0::Init(this, engine_raw, priority, clear_color, hSpace).
// Tracks every OBJ text canvas (NPC dialogue boxes, signs, prompts) while leaving BG canvases untouched.
extern "C" void ph_text_obj_init(NtrCpu* c) {
    std::lock_guard<std::mutex> lock(ph::g_mutex);
    auto& canvas = ph::g_canvases[c->r[0]];
    ph::clear_original(canvas);
    canvas.glyphs.clear();
}

// Main 0x0203DDB8 (before): UnkStruct_0203dae0::Deinit(this).
extern "C" void ph_text_obj_deinit(NtrCpu* c) {
    std::lock_guard<std::mutex> lock(ph::g_mutex);
    if (auto it = ph::g_canvases.find(c->r[0]); it != ph::g_canvases.end()) {
        ph::clear_original(it->second);
        ph::g_canvases.erase(it);
    }
}

// Main 0x020331C0 (before): UnkStruct_02032f0c::vfunc_10(this, clear_color, ...) -- clears the entire CharCanvas.
extern "C" void ph_text_clear(NtrCpu* c) {
    std::lock_guard<std::mutex> lock(ph::g_mutex);
    if (auto it = ph::g_canvases.find(c->r[0]); it != ph::g_canvases.end()) {
        ph::clear_original(it->second);
        it->second.glyphs.clear();
    }
}

// Main 0x020294C4 (before): NNS_G2dCharCanvasClearArea(pCC, cl, x, y, w, h).
// Removes recorded glyphs inside the cleared rectangle so partial box clears never leave stale text.
extern "C" void ph_text_clear_area(NtrCpu* c) {
    const uint32_t this_obj = c->r[0] - 0x10u;
    const int32_t x = static_cast<int32_t>(c->r[2]);
    const int32_t y = static_cast<int32_t>(c->r[3]);
    const int32_t w = static_cast<int32_t>(ntr_rd32(c, c->r[13] + 0u));
    const int32_t h = static_cast<int32_t>(ntr_rd32(c, c->r[13] + 4u));
    if (w <= 0 || h <= 0) return;
    std::lock_guard<std::mutex> lock(ph::g_mutex);
    auto it = ph::g_canvases.find(this_obj);
    if (it == ph::g_canvases.end() || it->second.glyphs.empty()) return;
    auto& glyphs = it->second.glyphs;
    glyphs.erase(std::remove_if(glyphs.begin(), glyphs.end(), [&](const ph::RecordedGlyph& g) {
        const int32_t gx = g.x + std::max<int32_t>(1, g.glyph_w) / 2;
        const int32_t gy = g.y + std::max<int32_t>(1, g.cell_h) / 2;
        return gx >= x && gx < x + w && gy >= y && gy < y + h;
    }), glyphs.end());
}

// Main 0x020296E0 (instead): NNS_G2dCharCanvasDrawChar(pCC, pFont, x, y, cl, ccode).
// When HD text is enabled and the target is a tracked OBJ canvas with a glyph supported by our TrueType font,
// records the glyph and skips 1x bitmap rasterization (returning the exact DS charWidth so line wrap and timing
// remain bit-identical to the original game).
extern "C" int ph_text_draw_char(NtrCpu* c) {
    // (HD text off: the glyph is still recorded, for text_lines, and the DS draws it as ever)
    const bool hd = ph::hd_text_enabled();

    const uint32_t pCC = c->r[0];
    const uint32_t pFont = c->r[1];
    const int32_t x = static_cast<int32_t>(c->r[2]);
    const int32_t y = static_cast<int32_t>(c->r[3]);
    const uint32_t cl = ntr_rd32(c, c->r[13] + 0u);
    const uint16_t ccode = ntr_rd16(c, c->r[13] + 4u);
    const uint32_t this_obj = pCC - 0x10u;

    // A button's icon ("Button names in text" with Button icons, button_icons.hpp): no letter of the game's font, so
    // it is ours to draw with HD text on or off. As tall as the presenter draws it beside the text (capitals 9.2).
    if (ntr::icons::is_icon(ccode)) {
        ph::NftrMetrics m;
        ph::NftrMetrics step, space;  // (the character the font has for one it lacks: what the game steps past it)
        if (!ph::lookup_nftr_metrics(c, pFont, 'A', m) || !ph::lookup_nftr_metrics(c, pFont, ccode, step) ||
            !ph::lookup_nftr_metrics(c, pFont, ' ', space))
            return 0;
        const float cell = float(m.cell_h > 0 ? m.cell_h : 16) / 16.0f;
        const int wide = std::max(1, int(ntr::icons::advance(ccode, 9.2f * cell) + 0.5f));
        ph::RecordedGlyph g;
        g.codepoint = ccode;
        // (in the middle of its step and the space put after it: icons::spaced)
        const int icon_left = std::max(0, (int(step.char_w) + int(space.char_w) - wide) / 2);
        g.x = static_cast<int16_t>(x + icon_left);
        g.left = static_cast<int8_t>(std::min(icon_left, 127));
        g.y = static_cast<int16_t>(y);
        g.cell_h = m.cell_h > 0 ? m.cell_h : 16;
        g.baseline = m.baseline > 0 ? m.baseline : 14;
        g.glyph_w = static_cast<uint8_t>(wide);
        g.char_w = static_cast<int8_t>(wide);
        g.color_idx = static_cast<uint8_t>(cl & 0xFu);
        g.bpp = m.bpp > 0 ? m.bpp : 2;
        std::lock_guard<std::mutex> lock(ph::g_mutex);
        // (Not one of the text boxes: its width is left free, nothing else would show there.)
        if (auto it = ph::g_canvases.find(this_obj); it != ph::g_canvases.end()) it->second.glyphs.push_back(g);
        c->r[0] = static_cast<uint32_t>(wide);
        return 1;
    }

    const bool korean = ph::g_addresses == &ph::hook_addresses::kKorea;
    const stbtt_fontinfo* font = (hd || korean) ? ph::ensure_font() : nullptr;
    if (hd && !font) return 0;

    const uint16_t render_code = korean ? ph::korean_text_code(ccode) : ph::remap_codepoint(ccode);
    const bool space = ph::is_whitespace(render_code);
    ph::NftrMetrics m;
    if (!ph::lookup_nftr_metrics(c, pFont, ccode, m)) return 0;
    // Left to the DS: a Private Use Area symbol (the game's own button and icon glyphs), a letter the HD font lacks, a
    // rotated or vertical one. With HD text on, its row is noted: the next letter there goes on from its DS place, so
    // the HD layout's narrower words never run under the symbol (hd_layout.hpp).
    const bool missing = font && !space && !stbtt_FindGlyphIndex(font, int(render_code));
    if (missing && korean && !(ccode >= 0xE000u && ccode <= 0xF8FFu)) {
        std::lock_guard<std::mutex> lock(ph::g_mutex);
        if (auto it = ph::g_canvases.find(this_obj); it != ph::g_canvases.end()) {
            it->second.needs_original = true;
            if (!ph::g_original_text.exchange(true))
                std::fprintf(stderr, "text: AZEK missing U+%04X, keeping original dialogue visible\n", unsigned(render_code));
        }
    }
    if ((ccode >= 0xE000u && ccode <= 0xF8FFu) || missing ||
        m.flags != 0) {
        if (hd) {
            std::lock_guard<std::mutex> lock(ph::g_mutex);
            if (auto it = ph::g_canvases.find(this_obj); it != ph::g_canvases.end()) it->second.kept_y = static_cast<int16_t>(y);
        }
        return 0;
    }

    {
        std::lock_guard<std::mutex> lock(ph::g_mutex);
        auto it = ph::g_canvases.find(this_obj);
        if (it == ph::g_canvases.end()) return 0;  // BG canvas or untracked canvas
        if (!space) {
            ph::RecordedGlyph g;
            g.codepoint = render_code;
            g.x = static_cast<int16_t>(x + int32_t(m.left));
            g.left = m.left;
            g.y = static_cast<int16_t>(y);
            g.cell_h = m.cell_h > 0 ? m.cell_h : 16;
            g.baseline = m.baseline > 0 ? m.baseline : 14;
            g.glyph_w = m.glyph_w > 0 ? m.glyph_w : static_cast<uint8_t>(std::max<int>(1, m.char_w));
            g.char_w = m.char_w;
            g.color_idx = static_cast<uint8_t>(cl & 0xFu);
            g.bpp = m.bpp > 0 ? m.bpp : 2;
            if (!hd) g.color_idx |= ph::kDsDrawn;
            if (it->second.kept_y == g.y) g.color_idx |= ph::kAfterKept;
            it->second.kept_y = -1;
            it->second.glyphs.push_back(g);
        }
    }

    if (!hd) return 0;
    c->r[0] = static_cast<uint32_t>(static_cast<int32_t>(m.char_w));
    return 1;
}

// Main 0x0203E16C (before): UnkStruct_0203dae0::Draw(this, screen_x, screen_y, params).
// Called every render tick while an OBJ text box is on screen.
extern "C" void ph_text_obj_draw(NtrCpu* c) {
    const uint32_t this_obj = c->r[0];
    // Same visibility check as UnkStruct_0203dae0::Draw: VRAM slot == -1 or num_objs <= 0 means not drawn.
    if (ntr_rd32(c, this_obj + 280u) == 0xFFFFFFFFu) return;
    if (static_cast<int8_t>(ntr_rd8(c, this_obj + 287u)) <= 0) return;

    const int32_t screen_x = static_cast<int32_t>(c->r[1]);
    const int32_t screen_y = static_cast<int32_t>(c->r[2]);
    // Exact 2D engine resolution (matches fn_main_02032fa0 -> fn_main_020353e4).
    const int engine = (ntr_rd8(c, ph::g_addresses->single_engine_flag) != 0) ? 0 : (ntr_rd8(c, this_obj + ph::text_engine_field(ph::g_addresses)) ? 1 : 0);
    // Exact 4-bit hardware OBJ palette from sprite 0's OAM attr2 at this + 88 (bits 12..15).
    const uint8_t pal_idx = static_cast<uint8_t>((ntr_rd16(c, this_obj + 88u) >> 12) & 0xFu);
    // The box: its CharCanvas (at this + 0x10) is areaWidth x areaHeight characters (after charBase).
    const int32_t box_w = int32_t(ntr_rd32(c, this_obj + 0x10u + 4u)) * 8, box_h = int32_t(ntr_rd32(c, this_obj + 0x10u + 8u)) * 8;

    std::lock_guard<std::mutex> lock(ph::g_mutex);
    // Where the box is, for the minimap (with HD text off too).
    if (box_w > 0 && box_h > 0 && box_w <= 512 && box_h <= 384)
        ph::g_box_pending[engine].push_back({float(screen_x), float(screen_y), float(screen_x + box_w), float(screen_y + box_h)});
    // (A text box made before a save state was loaded was never seen by ph_text_obj_init: known from here, as in
    // Spirit Tracks, so its next page can show a button's icon.)
    auto it = ph::g_canvases.try_emplace(this_obj).first;
    if (it->second.glyphs.empty()) return;
    // Its lines of text (the glyphs by their row), for the choice selector: HD text on or off.
    {
        auto& lines = ph::g_line_pending[engine];
        const size_t first = lines.size();
        for (const ph::RecordedGlyph& g : it->second.glyphs) {
            const float x0 = float(screen_x + int32_t(g.x)), x1 = x0 + float(std::max<int>(1, g.glyph_w));
            const float y0 = float(screen_y + int32_t(g.y)), y1 = y0 + float(g.cell_h);
            bool found = false;
            for (size_t k = first; k < lines.size(); k++) {
                if (lines[k].y0 != y0) continue;
                lines[k].x0 = std::min(lines[k].x0, x0), lines[k].x1 = std::max(lines[k].x1, x1);
                lines[k].y1 = std::max(lines[k].y1, y1);
                found = true;
                break;
            }
            if (!found) lines.push_back({x0, y0, x1, y1});
        }
    }
    // The setting controls new writes. A restored or still-visible HD glyph
    // has no DS pixels, so keep drawing it until its canvas is cleared.
    const bool can_present = ph::can_present_text();
    const bool subtitles = ph::subtitles_recorded();

    auto& dst = ph::g_pending[engine];
    dst.reserve(dst.size() + it->second.glyphs.size());
    for (const ph::RecordedGlyph& g : it->second.glyphs) {
        // The DS's own pixels are there (HD text off when it was written): only the subtitles want the letter.
        const bool ds = (g.color_idx & ph::kDsDrawn) != 0;
        if (ds && !subtitles) continue;
        if (!can_present && !ds && !ntr::icons::is_icon(g.codepoint)) continue;
        ph::PendingEntry e;
        e.glyph.codepoint = g.codepoint;
        e.glyph.ds_x = float(screen_x + int32_t(g.x));
        e.glyph.ds_y = float(screen_y + int32_t(g.y));
        e.glyph.cell_h = float(g.cell_h);
        e.glyph.baseline = float(g.baseline);
        e.glyph.slot_w = float(g.glyph_w);
        e.glyph.char_w = float(g.char_w);
        e.glyph.ds_left = float(g.left);
        e.glyph.after_kept = (g.color_idx & ph::kAfterKept) != 0;
        e.glyph.box_x0 = float(screen_x);
        e.glyph.box_y0 = float(screen_y);
        e.glyph.box_x1 = float(screen_x + std::clamp(box_w, 0, 512));
        e.glyph.box_y1 = float(screen_y + std::clamp(box_h, 0, 384));
        e.glyph.ds_drawn = ds;
        e.pal_idx = pal_idx;
        // 2bpp NFTR: v=1..3 maps to palette cl + v - 1; solid fill (v=3) is (cl + 2) & 0xF.
        e.solid_color_idx = static_cast<uint8_t>((g.bpp >= 2 ? (g.color_idx + 2u) : g.color_idx) & 0xFu);
        dst.push_back(e);
    }
}

// Overlay 0 0x020D12C4 (USA) / 0x020D1324 (Europe) (instead): a message over the sea chart drawn (this, x, y): its bubble
// and its words (the canvas it is itself). While its words are shown elsewhere it is only noted (set_message_left_out).
// Nothing but the picture changes: the message runs on as ever.
extern "C" int ph_text_sea_draw(NtrCpu* c) {
    if (ph::needs_original_text()) return 0;
    if (!ph::g_leave_out.load(std::memory_order_relaxed)) return 0;
    if (!ph::hd_text_enabled() && !ph::subtitles_recorded()) return 0;
    const uint32_t self = c->r[0], way = ntr_rd32(c, self + 0x124u);
    const auto s16 = [c](uint32_t at) { return int32_t(static_cast<int16_t>(ntr_rd16(c, at))); };
    if (s16(self + 0x15Cu) <= 0 || !ph::valid_main_ram(way)) return 0;  // (not shown)
    const int phase = static_cast<int8_t>(ntr_rd8(c, way + 0x29u));
    if (phase == 4) return 0;  // (a small balloon over the ship, on the touch screen, before the bubble opens)
    const int engine = (ntr_rd8(c, ph::g_addresses->single_engine_flag) != 0) ? 0 : (ntr_rd8(c, self + ph::text_engine_field(ph::g_addresses)) ? 1 : 0);
    const bool swap = ((ntr_rd32(c, ph::kPowCnt1) >> 15) & 1u) != 0;
    if (swap != (engine == 0)) return 0;  // (the touch screen's)
    if (phase == 2 && s16(way + 4u) >= 4) {  // (the bubble is open: the game draws the words from here on)
        // Round its middle (+0x158, +0x15A; its size in characters at +0x14, +0x18). The bubble's last bit of way is
        // not counted: the words are not shown there.
        const uint32_t r1 = c->r[1], r2 = c->r[2];
        c->r[1] = uint32_t(int32_t(r1) + s16(self + 0x158u) - int32_t(ntr_rd32(c, self + 0x14u)) * 4);
        c->r[2] = uint32_t(int32_t(r2) + s16(self + 0x15Au) - int32_t(ntr_rd32(c, self + 0x18u)) * 4);
        ph_text_obj_draw(c);
        c->r[1] = r1, c->r[2] = r2;
    }
    std::lock_guard<std::mutex> lock(ph::g_mutex);
    ph::g_left_out_pending[engine] = true;
    return 1;
}

// Main 0x020249DC (before): NNS_G2dApplyOamManagerToProxy(oam_mgr).
// Commits each 2D engine's pending HD text list at exact OAM flush time and resolves live OBJ palette & brightness.
extern "C" void ph_text_oam_flush(NtrCpu* c) {
    int engine = -1;
    if (c->r[0] == ph::g_addresses->oam_mgr) engine = 0;
    else if (c->r[0] == ph::g_addresses->oam_mgr + ph::hook_addresses::kOamMgrStep) engine = 1;
    else return;

    const uint32_t dispcnt = ntr_rd32(c, engine == 0 ? ph::kDispCntA : ph::kDispCntB);
    const bool obj_on = (dispcnt & (1u << 12)) != 0;
    const uint16_t mb = ntr_rd16(c, engine == 0 ? ph::kMasterBrightA : ph::kMasterBrightB);
    const uint8_t bright_mode = static_cast<uint8_t>((mb >> 14) & 3u);
    const uint8_t bright_factor = static_cast<uint8_t>(mb & 0x1Fu);

    // POWCNT1 bit 15: 1 => Engine A on top screen (layer 0); 0 => Engine A on bottom screen (layer 1).
    const bool swap = ((ntr_rd32(c, ph::kPowCnt1) >> 15) & 1u) != 0;
    const int layer = (engine == 0) ? (swap ? 0 : 1) : (swap ? 1 : 0);

    std::lock_guard<std::mutex> lock(ph::g_mutex);
    auto& pending = ph::g_pending[engine];
    // Two-screen 3D (set_dual_screen_3d): a screen keeps the text engine A drew on it last frame, as the picture shown
    // there is engine A's from last frame; engine B's (a copy of that frame) goes nowhere.
    static std::vector<ntr::HdGlyph> unshown_glyphs;
    static std::vector<ph::TextBox> unshown_boxes;
    static std::vector<ph::TextBox> unshown_lines;
    const bool unshown = engine == 1 && ph::g_dual_3d.load(std::memory_order_relaxed);
    auto& visible = unshown ? unshown_glyphs : ph::g_visible[layer];
    auto& boxes = unshown ? unshown_boxes : ph::g_box_visible[layer];
    auto& lines = unshown ? unshown_lines : ph::g_line_visible[layer];
    if (ph::g_dual_3d.load(std::memory_order_relaxed)) visible.clear();  // (else: hd_text_frame)
    boxes.clear();
    lines.clear();
    if (obj_on && !(bright_mode != 0 && bright_factor >= 16)) boxes = ph::g_box_pending[engine], lines = ph::g_line_pending[engine];
    ph::g_box_pending[engine].clear();
    ph::g_line_pending[engine].clear();
    if (!unshown && layer == 0) ph::g_left_out = ph::g_left_out_pending[engine];
    ph::g_left_out_pending[engine] = false;
    // The engine's sprites, for the touch menus' selector (touch_objs): its OAM as the screen shows it now, before
    // this flush's sprites reach it. Only while asked for; not for a copy that is not shown (two-screen 3D's engine B).
    if (!unshown && ph::g_objs_on.load(std::memory_order_relaxed)) {
        auto& objs = ph::g_obj_visible[layer];
        if (obj_on && !(bright_mode != 0 && bright_factor >= 16))
            ntr::read_oam([c](uint32_t a) { return ntr_rd16(c, a); }, engine == 0 ? 0x07000000u : 0x07000400u, objs);
        else
            objs.clear();
        ph::g_obj_seq[layer]++;
    }
    // The top screen's speech bubble, from the same sprites: on the screen before its text box is known.
    if (!unshown && layer == 0) {
        ph::g_top_bubble = {0, 0, 0, 0};
        if (obj_on && !(bright_mode != 0 && bright_factor >= 16) && (ph::hd_text_enabled() || ph::subtitles_recorded())) {
            static thread_local std::vector<ntr::ObjRect> objs;
            ntr::read_oam([c](uint32_t a) { return ntr_rd16(c, a); }, engine == 0 ? 0x07000000u : 0x07000400u, objs);
            auto& b = ph::g_top_bubble;
            if (!ntr::speech_bubble(objs, b.x0, b.y0, b.x1, b.y1)) b = {0, 0, 0, 0};
        }
    }

    if (!ph::g_dual_3d.load(std::memory_order_relaxed)) {
        ph::g_flushed[engine].swap(pending);
    } else if (obj_on && !(bright_mode != 0 && bright_factor >= 16)) {
        const ph::Read16 rd16 = [c](uint32_t a) { return uint16_t(ntr_rd16(c, a)); };
        ph::resolve_text(rd16, engine, dispcnt, pending, visible);
    }
    pending.clear();
}
