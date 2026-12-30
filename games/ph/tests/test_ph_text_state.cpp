// HD text and a save state taken in the middle of a sentence (ph_text.cpp's hooks over a made-up DS memory, no ROM):
// the text recorded beside it (.hdtext) brings the box back whole. A .state copied without it loses what was written.
#include <cstdio>
#include <cstring>
#include <vector>

#include "button_icons.hpp"
#include "ntr/recomp.h"
#include "ph_hook_addresses.hpp"
#include "ph_text.hpp"
#include "ph_text_layout.hpp"

namespace ph {
extern const unsigned char kHdFontData[] = {0};  // (the menu's font: not used here)
extern const size_t kHdFontSize = 1;
}  // namespace ph
namespace ntr::icons {
float advance(uint32_t, float) { return 8.0f; }
}  // namespace ntr::icons

namespace {
constexpr uint32_t kRam = 0x02000000u, kRamSize = 0x400000u;
constexpr uint32_t kObj = kRam + 0x1000u, kPixels = kRam + 0x2000u, kFont = kRam + 0x8000u, kStack = kRam + 0x9000u;
constexpr uint32_t kW = 28, kH = 8;  // AZEK's dialogue box, in characters
std::vector<uint8_t> ram(kRamSize);
std::vector<uint8_t*> pages(1u << 20);
uint32_t powcnt = 0;
uint8_t single_engine = 0;
NtrCpu cpu{};
int bad = 0;

void check(bool ok, const char* what) {
    if (!ok) std::printf("  wrong: %s\n", what), ++bad;
}
void w32(uint32_t a, uint32_t v) { std::memcpy(&ram[a - kRam], &v, 4); }
void w16(uint32_t a, uint16_t v) { std::memcpy(&ram[a - kRam], &v, 2); }

// A font of one width, every character its first glyph.
void make_font() {
    const uint32_t finf = kFont + 0x20, cglp = kFont + 0x40, cwdh = kFont + 0x60;
    w32(kFont, finf), w32(finf + 8, cglp), w32(finf + 12, cwdh), w32(finf + 16, 0);
    ram[cglp + 1 - kRam] = 16, ram[cglp + 4 - kRam] = 14, ram[cglp + 6 - kRam] = 2;
    w16(cwdh + 2, 0xFFFF);
    for (uint32_t i = 0; i < 3; i++) ram[cwdh + 8 + i - kRam] = i ? 12 : 0;
}
void make_box(const ph::hook_addresses::Addresses& at, bool top) {
    std::memset(&ram[kObj - kRam], 0, 0x200);
    std::memset(&ram[kPixels - kRam], 0, kW * kH * 32);
    w32(kObj + 0x10, kPixels), w32(kObj + 0x14, kW), w32(kObj + 0x18, kH), w32(kObj + 0x1C, 4);
    w32(kObj + 280, 0), ram[kObj + 287 - kRam] = 8;
    ram[kObj + ph::text_engine_field(&at) - kRam] = 1;  // engine B ...
    powcnt = top ? 0 : 0x8000u;                         // ... on the top screen while A is not
}
// The game writes a letter: true if the DS's own drawing of it ran (then it leaves pixels).
bool letter(uint16_t code, int x) {
    cpu.r[0] = kObj + 0x10, cpu.r[1] = kFont, cpu.r[2] = uint32_t(x), cpu.r[3] = 16, cpu.r[13] = kStack;
    w32(kStack, 1), w32(kStack + 4, code);
    if (ph_text_draw_char(&cpu)) return false;
    ram[kPixels + uint32_t(x) - kRam] = 0x44;
    return true;
}
void draw() { cpu.r[0] = kObj, cpu.r[1] = 16, cpu.r[2] = 16, ph_text_obj_draw(&cpu); }
void clear() { cpu.r[0] = kObj, ph_text_clear(&cpu), std::memset(&ram[kPixels - kRam], 0, kW * kH * 32); }
// Engine B draws the box. Its flushed sprites are visible one frame later.
std::vector<ph::HdGlyph> visible(const ph::hook_addresses::Addresses& at, bool top) {
    draw();
    cpu.r[0] = at.oam_mgr + ph::hook_addresses::kOamMgrStep;
    ph_text_oam_flush(&cpu);
    ntr::Frame frame{};
    frame.dispcnt[1] = 1u << 12;
    const auto video16 = [](uint32_t addr) -> uint16_t { return addr == 0x04001000u ? 1u << 12 : 0; };
    ph::hd_text_frame(video16, frame, !top);
    ph::hd_text_frame(video16, frame, !top);
    std::vector<ph::HdGlyph> out;
    ph::hd_text_draw_list(top ? 0 : 1, out);
    return out;
}
uint32_t recorded() {  // letters recorded in the one box (hd_text_save: header of 3 words, then address and count)
    const auto s = ph::hd_text_save();
    uint32_t n = 0;
    if (s.size() >= 20) std::memcpy(&n, &s[16], 4);
    return n;
}

void run(const char* name, ph::Release release, uint16_t a, uint16_t b) {
    std::printf("%s\n", name);
    ph::set_text_release(release);
    if (ph::needs_original_text()) return (void)std::printf("  (no font for it here: not run)\n");
    const auto& at = *ph::hook_addresses::for_runtime(release);
    const auto half_sentence = [&](bool top, bool hd) {  // the box as it is when the state is taken
        ph::hd_text_reset(), ph::set_hd_text_enabled(hd, hd);
        make_box(at, top), cpu.r[0] = kObj, ph_text_obj_init(&cpu);
        letter(a, 0), letter(b, 12), draw();
    };

    // With its record beside it nothing is missing, whichever way the letters were written.
    for (const bool hd : {false, true}) {
        half_sentence(true, hd);
        const auto saved = ph::hd_text_save();
        ph::hd_text_reset(), ph::set_hd_text_enabled(true, true);
        check(ph::hd_text_restore(saved), "the record is read back");
        draw();
        check(!ph::needs_original_text() && recorded() == 2, "a box with its record keeps HD text");
        check(!letter(a, 24) && recorded() == 3, "... and goes on in it");
    }

    // A saved HD box has no DS pixels. Only its existing letters need an overlay
    // after loading with HD and subtitles off. New letters use the DS as usual.
    for (const bool top : {false, true}) {
        half_sentence(top, true);
        const auto saved = ph::hd_text_save();
        ph::hd_text_reset(), ph::set_hd_text_enabled(false, false);
        check(ph::hd_text_restore(saved), "HD box restored with HD off");
        auto glyphs = visible(at, top);
        check(glyphs.size() == 2 && glyphs[0].codepoint == a && glyphs[1].codepoint == b &&
              !glyphs[0].ds_drawn && !glyphs[1].ds_drawn, "both restored letters visible");
        ph::set_hd_text_paused(true);
        check(visible(at, top).empty(), "paused presentation hides restored text");
        ph::set_hd_text_paused(false);
        check(visible(at, top).size() == 2, "unpausing restores the same box with HD still off");
        check(letter(a, 24) && visible(at, top).size() == 2, "new DS letter not duplicated");
        cpu.r[0] = kObj + 0x10, cpu.r[2] = 0, cpu.r[3] = 16, cpu.r[13] = kStack;
        w32(kStack, 12), w32(kStack + 4, 16);
        ph_text_clear_area(&cpu);
        glyphs = visible(at, top);
        check(glyphs.size() == 1 && glyphs[0].codepoint == b, "partial clear removes only the first letter");
        clear();
        check(visible(at, top).empty(), "cleared box leaves no restored letters");
        check(letter(b, 0) && visible(at, top).empty(), "next page uses only DS pixels");

        half_sentence(top, false);
        const auto ds = ph::hd_text_save();
        ph::hd_text_reset(), ph::set_hd_text_enabled(true, false);
        check(ph::hd_text_restore(ds) && visible(at, top).empty(), "DS pixels not overdrawn after enabling HD");
        check(!letter(a, 24) && visible(at, top).size() == 1, "only the next HD letter needs the overlay");
    }

    if (release == ph::Release::Korea) {
        half_sentence(true, true);
        const auto legacy = ph::hd_text_save();
        // U+0378 is unassigned. The game has to keep the DS rendering of this symbol.
        check(letter(0x0378, 24) && ph::needs_original_text(), "missing glyph needs original screen");
        const auto saved = ph::hd_text_save();
        check(saved.size() > legacy.size() && !std::memcmp(saved.data(), legacy.data(), legacy.size()),
              "fallback state extends the original PHT1 record");
        ph::hd_text_reset();
        check(ph::hd_text_restore(saved) && ph::needs_original_text(), "restore original screen requirement");
        check(!letter(a, 36), "HD continues after DS symbol");
        auto glyphs = visible(at, true);
        check(glyphs.size() == 3 && glyphs.back().after_kept, "restore position after DS symbol");
        clear();
        check(!ph::needs_original_text(), "clearing restored fallback releases original screen");
        letter(0x0378, 24), clear(), letter(a, 0);
        glyphs = visible(at, true);
        check(glyphs.size() == 1 && !glyphs.front().after_kept, "clear drops pending DS symbol");
        check(ph::hd_text_restore(legacy) && !ph::needs_original_text() && recorded() == 2,
              "read original PHT1 without fallback metadata");
        auto broken = saved;
        broken.pop_back();
        check(!ph::hd_text_restore(broken) && ph::hd_text_save() == legacy,
              "truncated metadata does not replace live canvas");
        if (saved.size() >= legacy.size() + 16) {
            broken = saved;
            std::memset(broken.data() + legacy.size() + 8, 0, 4);
            check(!ph::hd_text_restore(broken) && ph::hd_text_save() == legacy,
                  "reject unknown fallback canvas");
        }
        // Once the following letter is recorded, only the page fallback remains.
        ph::hd_text_restore(saved), letter(a, 36);
        const auto page = ph::hd_text_save();
        ph::hd_text_reset();
        check(ph::hd_text_restore(page) && ph::needs_original_text(), "restore fallback without pending symbol");
        letter(b, 48);
        glyphs = visible(at, true);
        check(glyphs.size() == 4 && !glyphs.back().after_kept, "pending position consumed just once");
        cpu.r[0] = kObj, ph_text_obj_init(&cpu);
        check(!ph::needs_original_text(), "reinitializing canvas releases original screen");
    }

    // The page after a state loaded alone is whole again.
    half_sentence(true, false);
    ph::hd_text_reset(), ph::set_hd_text_enabled(true, true), draw();
    clear();
    letter(a, 0), letter(b, 12), draw();
    check(recorded() == 2 && !ph::needs_original_text(), "the next page is recorded from its start");
}
}  // namespace

extern "C" {
uint32_t ntr_read32_slow(NtrCpu*, uint32_t a) { return a == 0x04000304u ? powcnt : 0; }
uint32_t ntr_read16_slow(NtrCpu* c, uint32_t a) { return ntr_read32_slow(c, a & ~3u) >> (a & 2u) * 8u & 0xFFFFu; }
uint32_t ntr_read8_slow(NtrCpu*, uint32_t) { return single_engine; }
void ntr_write32_slow(NtrCpu*, uint32_t, uint32_t) {}
void ntr_write16_slow(NtrCpu*, uint32_t, uint32_t) {}
void ntr_write8_slow(NtrCpu*, uint32_t, uint32_t) {}
}

int main() {
    for (uint32_t i = 0; i < kRamSize >> NTR_PAGE_SHIFT; i++) pages[(kRam >> NTR_PAGE_SHIFT) + i] = &ram[size_t(i) << NTR_PAGE_SHIFT];
    cpu.read_pages = cpu.write_pages = pages.data();
    make_font();
    run("USA", ph::Release::Usa, 'A', 'b');
    run("Europe", ph::Release::Europe, 'A', 'b');
    run("Korea", ph::Release::Korea, 0xC2DC, 0xC5D0);  // 시에 (Windows with Malgun Gothic)
    std::printf("ph_text_state: %s\n", bad ? "FAIL" : "ok");
    return bad ? 1 : 0;
}
