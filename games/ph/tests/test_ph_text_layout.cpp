// Where each release keeps a text object's 2D engine, without a ROM.
#include <cstdio>
#include <initializer_list>

#include "ph_text_layout.hpp"

namespace hooks = ph::hook_addresses;
static_assert(ph::korean_text_code(0xFF65) == 0x00B7 && ph::korean_text_code(0x30FB) == 0x00B7);
static_assert(ph::korean_text_code(0x4E00) == 0xFF5E && ph::korean_text_code(0xAC00) == 0xAC00);
static_assert(sizeof(hooks::Addresses) == 20 * sizeof(uint32_t));
static_assert(ph::text_engine_field(&hooks::kUsa) == 0x50 && ph::text_engine_field(&hooks::kEur) == 0x50);
static_assert(ph::text_engine_field(&hooks::kKorea) == 0x52);

// AZEK with and without a usable font. Supply the result of needs_original_text()
// directly so the same test runs on every host, regardless of installed fonts.
static int check_text_view() {
    using ntr::Layout;
    int bad = 0;
    for (Layout saved : {Layout::Bottom, Layout::Top, Layout::Both, Layout::Single, Layout::Auto}) {
        for (int mask = 0; mask < 4; ++mask) {
            const bool hd = mask & 1, sub = mask & 2;
            const auto missing = ph::text_view(saved, hd, sub, true);
            const auto available = ph::text_view(saved, hd, sub, false);
            if (missing.layout != (mask ? Layout::Both : saved) || missing.hd_text || missing.subtitles ||
                missing.original_only != (mask != 0) || available.layout != saved || available.hd_text != hd ||
                available.subtitles != sub || available.original_only) {
                std::fprintf(stderr, "text view: layout=%d mask=%d\n", int(saved), mask);
                ++bad;
            }
        }
    }
    return bad;
}

int main() {
    std::vector<ntr::HdGlyph> top;
    for (char16_t c : std::u16string_view(u"플레이어의이름을")) top.push_back({c});
    if (ph::name_entry(top) || ph::name_entry({})) return 1;
    for (char16_t c : std::u16string_view(u"결정해주십시오.")) top.push_back({c});
    if (!ph::name_entry(top)) return 1;
    top.front().codepoint = u'다';
    if (ph::name_entry(top)) return 1;
    // Bytes +0x50..+0x53 of AZEK text objects, read from the running game: top dialogue (engine B), touch dialogue (A).
    struct { unsigned char bytes[4]; int engine; } const seen[] = {{{0, 0, 1, 1}, 1}, {{0, 0, 0, 1}, 0}};
    // The release as the frontend picks it, at run time.
    const uint32_t at = ph::text_engine_field(hooks::for_runtime(ph::release_for("AZEK"))) - 0x50;
    int bad = check_text_view();
    for (const auto& s : seen)
        if (at >= sizeof s.bytes || (s.bytes[at] ? 1 : 0) != s.engine) ++bad;
    for (const char* code : {"AZEE", "AZEP"})
        if (ph::text_engine_field(hooks::for_runtime(ph::release_for(code))) != 0x50) ++bad;
    std::printf("ph_text_layout: %s\n", bad ? "FAIL" : "ok");
    return bad ? 1 : 0;
}
