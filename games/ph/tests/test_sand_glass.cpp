// Unit tests for SandMotion, SandGlass, and sand_clock (games/ph/frontend/src/sand_glass.hpp)
// and NitroFS/NARC/NFTR sprite & font helpers (engine/frontend/src/rom_sprites.hpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "rom_sprites.hpp"
#include "sand_glass.hpp"

#define CHECK(cond)                                                                                           \
    do {                                                                                                      \
        if (!(cond)) {                                                                                        \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            std::abort();                                                                                     \
        }                                                                                                     \
    } while (0)

namespace {

constexpr uint32_t kInk = 0xFF412000, kMetal = 0xFFBDB494, kGlass = 0xFF4A6A20, kShine = 0xFF627B41,
                   kSandDark = 0xFF006A9C, kSandMid = 0xFF088BAC, kSandLight = 0xFF10ACC5;

struct Glass {
    static constexpr int W = 41, H = 60, kNeck = 30;
    ntr::SpriteAtlas atlas;
    ntr::SpriteRect low{3, 2, W, H}, full{50, 2, W, H};
    static int half(int y) {
        if (y < 8 || y > 52) return -1;
        if (y >= 29 && y <= 31) return 2;
        return std::min({14, 2 + std::abs(y - kNeck), (y < kNeck ? y - 8 : 52 - y) * 2 + 6});
    }
    Glass() {
        atlas.width = 100, atlas.height = 64, atlas.rgba.assign(6400, 0);
        for (const bool most : {false, true})
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    const ntr::SpriteRect& to = most ? full : low;
                    uint32_t& p = atlas.rgba[size_t(to.y + y) * 100 + size_t(to.x + x)];
                    const int off = std::abs(x - W / 2), h = half(y);
                    if (y < 6 || y > 54) p = off < 16 ? (y == 5 || y == 55 ? kShine : kMetal) : 0;
                    else if (h < 0) p = off < 16 ? kInk : 0;
                    else if (off > h) p = off == h + 1 ? kInk : y >= 20 && y < 24 && off >= 18 ? kShine : 0;
                    else if (y >= (most ? 33 : 46))
                        p = y == (most ? 33 : 46) ? kSandDark : x < W / 2 + 4 ? kSandLight : kSandMid;
                    else p = x < W / 2 + 4 ? kShine : kGlass;
                }
    }
    static bool is_sand(uint32_t p) { return p == kSandDark || p == kSandMid || p == kSandLight; }
};

void test_sand_motion() {
    using ph::SandMotion;
    constexpr uint32_t kAll = 36000;
    SandMotion m;
    uint64_t now = 1000;
    for (int i = 0; i < 300; i++, now += 16) {
        const SandMotion::Look l = m.frame(kAll, kAll, now);
        CHECK(l.above == 0 && !l.falls && l.turn == 0);
    }
    uint32_t left = kAll;
    float last = 0;
    const uint64_t began = now;
    for (; now < began + SandMotion::kTurn; now += 16) {
        const SandMotion::Look l = m.frame(--left, kAll, now);
        CHECK(!l.falls && l.above == 0 && l.turn >= last && l.turn - last < 0.06f && l.turn < 1);
        last = l.turn;
    }
    CHECK(last > 0.95f);
    for (int i = 0; i < 100; i++, now += 16) {
        const SandMotion::Look l = m.frame(--left, kAll, now);
        CHECK(l.falls && l.turn == 0 && std::abs(l.above - float(left) / float(kAll)) < 0.0001f);
    }
    for (const uint64_t from = now; now < from + SandMotion::kStill - 20; now += 16)
        CHECK(m.frame(left, kAll, now).falls);
    now += 60;
    for (int i = 0; i < 100; i++, now += 16) {
        const SandMotion::Look l = m.frame(left, kAll, now);
        CHECK(!l.falls && l.turn == 0 && l.above > 0.99f && l.above < 1);
    }
    left -= 1800;
    CHECK(m.frame(left, kAll, now).falls);
    left += 900;
    now += 16;
    CHECK(std::abs(m.frame(left, kAll, now).above - float(left) / float(kAll)) < 0.0001f);
    now += 16;
    CHECK(m.frame(0, kAll, now).above == 0 && !m.frame(0, kAll, now).falls);
    now += 16;
    last = 0;
    SandMotion::Look l;
    for (const uint64_t from = now; now < from + SandMotion::kTurn + 32; now += 16) {
        l = m.frame(kAll, kAll, now);
        CHECK(!l.falls && (l.turn == 0 || (l.above == 1 && l.turn >= last)));
        if (l.turn > 0) last = l.turn;
    }
    CHECK(last > 0.95f && l.turn == 0 && l.above == 0);
    SandMotion other;
    l = other.frame(12000, kAll, 5);
    CHECK(l.turn == 0 && l.above > 0.3f && l.above < 0.35f && !l.falls);
    l = other.frame(43200, 43200, 21);
    CHECK(l.turn == 0 && l.above == 0 && !l.falls);
    SandMotion none;
    for (uint64_t t = 0; t < 2000; t += 100)
        CHECK(none.frame(0, 0, t).above == 0 && !none.frame(0, 0, t).falls && none.frame(0, 0, t).turn == 0);
}

void test_sand_glass() {
    Glass g;
    ph::SandGlass s;
    CHECK(!s.ok());
    CHECK(s.build(g.atlas, g.low, g.full) && s.ok() && s.width() == Glass::W && s.height() == Glass::H);
    const int all_above = s.grains_above(1), all_below = s.grains_below(0);
    CHECK(all_above > 200 && all_below > 200 && s.grains_above(0) == 0 && s.grains_below(1) == 0);
    for (int k = 0; k <= 40; k++) {
        const float level = float(k) / 40;
        CHECK(std::abs(s.grains_above(level) - int(std::lround(level * float(all_above)))) <= 1);
        CHECK(std::abs(s.grains_below(level) - int(std::lround((1 - level) * float(all_below)))) <= 1);
        if (k) CHECK(s.grains_above(level) >= s.grains_above(float(k - 1) / 40));
        std::vector<uint32_t> still;
        for (int step = 0; step < 12; step++) {
            const std::vector<uint32_t> p = s.picture(level, step);
            CHECK(p.size() == size_t(Glass::W * Glass::H));
            int above = 0, below = 0;
            for (int y = 0; y < Glass::H; y++)
                for (int x = 0; x < Glass::W; x++) {
                    const uint32_t now = p[size_t(y * Glass::W + x)];
                    const uint32_t was = g.atlas.rgba[size_t(g.low.y + y) * 100 + size_t(g.low.x + x)];
                    const bool in = Glass::half(y) >= 0 && std::abs(x - Glass::W / 2) <= Glass::half(y);
                    if (!in) CHECK(now == was);
                    else CHECK(Glass::is_sand(now) || now == kGlass || now == kShine);
                    if (in && Glass::is_sand(now)) (y < Glass::kNeck ? above : below)++;
                }
            const int falls = level > 0 ? Glass::H / 2 + 2 : 0;
            CHECK(above >= s.grains_above(level) && above <= s.grains_above(level) + falls);
            CHECK(below >= s.grains_below(level) && below <= s.grains_below(level) + falls);
            if (level == 0) CHECK(above == 0 && below == s.grains_below(0));
            if (step == 0) still = p;
        }
        bool moves = false;
        for (int step = 1; step < 12; step++) moves |= s.picture(level, step) != still;
        CHECK(moves == (level > 0));
    }
    const std::vector<uint32_t> first = s.picture(0.5f, 0), second = s.picture(0.5f, 1);
    bool runs = false;
    for (int y = Glass::kNeck; y < 40; y++) {
        const uint32_t now = second[size_t((y + 1) * Glass::W + Glass::W / 2)];
        CHECK(first[size_t(y * Glass::W + Glass::W / 2)] == now && Glass::is_sand(now));
        runs |= now != second[size_t(y * Glass::W + Glass::W / 2)];
    }
    CHECK(runs);
    CHECK(s.grains_above(0.0001f) >= 1 && s.grains_below(0.9999f) >= 1);
    CHECK(s.grains_above(7) == all_above && s.grains_above(-7) == 0);
    const std::vector<uint32_t> half = s.picture(0.5f, 0);
    CHECK(Glass::is_sand(half[size_t(27 * Glass::W + Glass::W / 2 + 2)]) &&
          !Glass::is_sand(half[size_t(10 * Glass::W + Glass::W / 2 + 2)]));
    CHECK(Glass::is_sand(half[size_t(51 * Glass::W + Glass::W / 2 + 2)]) &&
          !Glass::is_sand(half[size_t(34 * Glass::W + Glass::W / 2 + 1)]));
    for (const float level : {0.0f, 0.3f, 1.0f}) {
        const std::vector<uint32_t> still = s.picture(level, 0, false);
        for (int step = 1; step < 5; step++) CHECK(s.picture(level, step, false) == still);
        if (level > 0) CHECK(s.picture(level, 0) != still);
    }
    ph::SandGlass none;
    CHECK(!none.build(g.atlas, g.low, g.low) || none.ok());
    CHECK(!none.build(g.atlas, g.low, {0, 0, 10, 10}) && !none.ok());
    CHECK(!none.build(g.atlas, {}, {}) && !none.ok());
    Glass flat;
    for (uint32_t& p : flat.atlas.rgba) p = p ? kMetal : 0;
    CHECK(!none.build(flat.atlas, flat.low, flat.full) && !none.ok());
    CHECK(ph::sand_clock(0) == "0:00" && ph::sand_clock(1) == "0:01" && ph::sand_clock(60) == "0:01" &&
          ph::sand_clock(61) == "0:02");
    CHECK(ph::sand_clock(36000) == "10:00" && ph::sand_clock(90000) == "25:00");

    // Empty/invalid ROM gracefully produces empty atlas and invalid RomFont.
    const std::vector<uint8_t> empty_rom;
    const ntr::SpriteAtlas empty_atlas = ntr::build_sprite_atlas(empty_rom, {{"/Missing.bin", 0}});
    CHECK(empty_atlas.rects.size() == 1 && empty_atlas.rects[0].w == 0);
    CHECK(!ntr::load_rom_font(empty_rom, "/Font/zeldaDS_15.nftr").ok());
}

}  // namespace

int main() {
    test_sand_motion();
    test_sand_glass();
    std::printf("test_sand_glass: all checks passed\n");
    return 0;
}
