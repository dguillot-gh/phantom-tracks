#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 4 of the Phantom Tracks remaster stack:
//   - PH & ST HUD state adapters (zero hardcoded hex offsets, safe fallback gating)
//   - Non-destructive DS 2D BG/OAM culling (BG0 always untouched, priority <= 1 corner bounds)
//   - Upfront ROM-baked 128x128 RGBA8 3D item icon atlas
//   - Native Remastered HUD overlay (DPI, safe margins, AYN Thor dual-screen minimap hide, dock hit test)
//   - Flex Font SDF conversion preserving exact original NFTR advance/kerning metrics
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "flex_font.hpp"
#include "hud_state.hpp"
#include "icon_baker.hpp"
#include "null_backends.hpp"
#include "ph_hud_adapter.hpp"
#include "remastered_hud_renderer.hpp"
#include "rom_asset_cache.hpp"
#include "st_hud_adapter.hpp"
#include "remaster_test_dir.hpp"

namespace fs = std::filesystem;
using namespace ntr::remaster;

static void test_ph_and_st_transitions_and_culling() {
    GameplayContext ctx{};
    auto make_ph = [&]() {
        ph::hud::PhHudSymbols sym{};
        sym.read_hp = []() { return 12; };
        sym.read_max_hp = []() { return 16; };
        sym.read_rupees = []() { return 420; };
        sym.read_equipped_item_id = []() { return 3u; };
        sym.read_context = [&]() { return ctx; };
        return ph::hud::poll_ph_hud_state(sym);
    };
    auto make_st = [&]() {
        st::hud::StHudSymbols sym{};
        sym.read_hp = []() { return 10; };
        sym.read_max_hp = []() { return 12; };
        sym.read_rupees = []() { return 777; };
        sym.read_equipped_item_id = []() { return 5u; };
        sym.read_context = [&]() { return ctx; };
        return st::hud::poll_st_hud_state(sym);
    };

    NullHudCompositorHook hook;

    // 1. Overworld active gameplay: allowed in Remastered, NEVER in Classic.
    ctx = GameplayContext{};
    ctx.in_active_gameplay = true;
    auto ph_ow = make_ph();
    auto st_ow = make_st();
    assert(ph_ow.suppress_ds_hud && st_ow.suppress_ds_hud);
    assert(!ph_ow.shouldSuppress(HudMode::Classic));
    assert(ph_ow.shouldSuppress(HudMode::Remastered));

    // BG0 (bit 0 = 3D) MUST stay 0 even if requested!
    apply_hud_cull_hook(hook, HudMode::Remastered, ph_ow, 0x0Fu);
    assert(hook.currentCullRule().enabled);
    assert((hook.currentCullRule().cull_bg_mask & 0x01u) == 0u);
    assert(hook.currentCullRule().cull_bg_mask == 0x0Eu);

    // OAM culling: ONLY priority <= 1 inside HUD corner bounds on Engine A.
    assert(should_cull_oam_sprite(HudMode::Remastered, ph_ow, 0, 0, 16, 16));   // top-left hearts
    assert(should_cull_oam_sprite(HudMode::Remastered, ph_ow, 0, 1, 220, 20));  // top-right item
    assert(should_cull_oam_sprite(HudMode::Remastered, ph_ow, 0, 1, 220, 170)); // bottom-right menu
    assert(!should_cull_oam_sprite(HudMode::Remastered, ph_ow, 0, 2, 16, 16));  // priority > 1 kept
    assert(!should_cull_oam_sprite(HudMode::Remastered, ph_ow, 0, 0, 128, 96)); // center world sprite kept
    assert(!should_cull_oam_sprite(HudMode::Remastered, ph_ow, 1, 0, 16, 16));  // Engine B untouched
    assert(!should_cull_oam_sprite(HudMode::Classic, ph_ow, 0, 0, 16, 16));     // Classic untouched

    // 2. Blocking transitions: pause, sea chart / rail map, dialogue, cutscene, touch puzzle, title.
    const char* states[] = {"pause", "chart_or_map", "dialogue", "cutscene", "touch_puzzle", "title"};
    for (int i = 0; i < 6; ++i) {
        (void)states[i];
        ctx = GameplayContext{};
        ctx.in_active_gameplay = (i != 5);
        if (i == 0) ctx.pause_or_inventory = true;
        if (i == 1) ctx.chart_or_map = true;
        if (i == 2) ctx.dialogue = true;
        if (i == 3) ctx.cutscene = true;
        if (i == 4) ctx.touch_puzzle = true;
        if (i == 5) ctx.title_screen = true;

        auto ph_b = make_ph();
        auto st_b = make_st();
        assert(!ph_b.suppress_ds_hud && !st_b.suppress_ds_hud);
        apply_hud_cull_hook(hook, HudMode::Remastered, ph_b, 0x0Fu);
        assert(!hook.currentCullRule().enabled);
    }

    // 3. Boss fight active gameplay restores Remastered suppression cleanly.
    ctx = GameplayContext{};
    ctx.in_active_gameplay = true;
    auto st_boss = make_st();
    assert(st_boss.suppress_ds_hud);
    apply_hud_cull_hook(hook, HudMode::Remastered, st_boss, 0x02u);
    assert(hook.currentCullRule().enabled);
}

static void test_icon_baker_atlas() {
    const fs::path temp_root = remaster_test_path("phantom_tracks_test_remaster_phase4");
    std::error_code ec;
    fs::remove_all(temp_root, ec);

    std::vector<ItemIconSpec> items = {
        {1u, 0.9f, 0.2f, 0.2f, {}},  // Boomerang / Heart etc.
        {2u, 0.2f, 0.8f, 0.9f, {}},  // Bomb / Bow
        {3u, 0.95f, 0.8f, 0.2f, {}}, // Hammer / Whirlwind
    };

    RomBakePipeline pipeline;
    pipeline.setStages({make_icon_bake_stage(items)});
    RemasterConfig cfg{};
    cfg.hud_remaster = true;
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, 0x11223344u, cfg));

    IconAtlas atlas;
    assert(load_icon_atlas(romCacheDirectory(temp_root, GameId::PH, 0x11223344u) / "icons", atlas));
    assert(!atlas.empty());
    assert(atlas.width == kItemIconSize * 2 && atlas.height == kItemIconSize * 2);

    IconAtlasRect r{};
    assert(atlas.lookup(2u, r));
    assert(r.w == kItemIconSize && r.h == kItemIconSize);
    assert(atlas.rgba8[3] == 0u);  // Transparent corner background

    fs::remove_all(temp_root, ec);
}

static void test_remastered_hud_renderer() {
    RemasteredHudRenderer hud;
    assert(hud.config().mode == HudMode::Classic);

    GameHudState state{};
    state.context.in_active_gameplay = true;
    state.suppress_ds_hud = true;

    // Classic default: 0.0 ms no-op.
    assert(!hud.render(1280.0f, 720.0f, state));

    // Single-screen Remastered with DPI + safe margin.
    HudRenderConfig cfg{};
    cfg.mode = HudMode::Remastered;
    cfg.dpi_scale = 2.0f;
    cfg.hud_safe_margin = 10.0f;
    cfg.physical_dual_screen = false;
    cfg.dock_expanded = true;
    hud.setConfig(cfg);

    auto layout = hud.computeLayout(1920.0f, 1080.0f, state);
    assert(layout.visible);
    assert(layout.show_minimap);
    assert(layout.hearts_rupees.x >= 50.0f);  // (16 + 10) * 2 = 52

    // Center stylus aim must NOT be swallowed by bottom item dock.
    assert(!hud.hitTestItemDock(960.0f, 540.0f, 1920.0f, 1080.0f, state));
    // Direct tap inside dock hits.
    assert(hud.hitTestItemDock(layout.item_dock.x + 10.0f, layout.item_dock.y + 10.0f,
                               1920.0f, 1080.0f, state));

    // Physical dual-screen mode (e.g. AYN Thor) auto-hides Engine B minimap.
    cfg.physical_dual_screen = true;
    hud.setConfig(cfg);
    auto dual_layout = hud.computeLayout(1920.0f, 1080.0f, state);
    assert(dual_layout.visible);
    assert(!dual_layout.show_minimap);
}

static void test_flex_font_preserves_metrics() {
    FlexFont font;
    assert(!font.enabled());

    NftrGlyph a{};
    a.codepoint = 'A';
    a.width = 6;
    a.height = 8;
    a.advance_width = 7;
    a.bearing_x = 1;
    a.bearing_y = 6;
    a.kerning = -1;
    a.bitmap.assign(6 * 8, 255u);
    a.bitmap[0] = 0u;
    a.bitmap[5] = 0u;

    font.registerGlyph(a, 2, 3.0f);
    assert(font.findGlyph('A') == nullptr);  // Disabled by default (Classic bitmap font)

    font.setEnabled(true);
    const FlexFontGlyph* g = font.findGlyph('A');
    assert(g != nullptr);
    assert(g->sdf_width == 12 && g->sdf_height == 16);
    assert(g->sdf_alpha.size() == 12u * 16u);
    // Exact original NFTR metrics preserved verbatim.
    assert(g->advance_width == a.advance_width);
    assert(g->bearing_x == a.bearing_x);
    assert(g->bearing_y == a.bearing_y);
    assert(g->kerning == a.kerning);
    assert(font.measureLineWidth({'A', 'A', 'A'}) == 3 * (7 + (-1)));
}

int main() {
    test_ph_and_st_transitions_and_culling();
    test_icon_baker_atlas();
    test_remastered_hud_renderer();
    test_flex_font_preserves_metrics();
    std::printf("test_remaster_phase4: all checks passed\n");
    return 0;
}
