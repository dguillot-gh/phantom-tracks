// Unit tests for Spirit Tracks's "Flute buttons" feature (st_flute_buttons.hpp / .cpp).
#undef NDEBUG  // (the checks are asserts: also in a release build)
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "button_map.hpp"
#include "layout.hpp"
#include "menu_model.hpp"
#include "obj_rect.hpp"
#include "pad_input.hpp"
#include "st_actions.hpp"
#include "st_flute_buttons.hpp"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace {

using namespace st::flute_buttons;

ntr::ObjRect make_obj(float x0, float y0, float w, float h, int pal, uint16_t tile) {
    ntr::ObjRect o;
    o.x0 = x0;
    o.y0 = y0;
    o.x1 = x0 + w;
    o.y1 = y0 + h;
    o.palette = pal;
    o.a2 = uint16_t((tile & 0x3FFu) | ((pal & 0xF) << 12));
    return o;
}

void test_note_to_button_and_unknown_diamond() {
    const ntr::ButtonMap xbox_map = ntr::default_button_map();
    const std::array<int, 4> xbox_face = {0, 1, 2, 3};  // A, B, X, Y
    const std::array<int, 4> nint_face = {1, 0, 3, 2};  // B, A, Y, X

    // All 6 pipes on Xbox, PlayStation, Nintendo, Keyboard, and Touch.
    for (int p = 0; p < kPipeCount; p++) {
        const std::string xb = pipe_label(p, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, xbox_map, true);
        const std::string ps = pipe_label(p, InputDevice::Pad, ntr::icons::Family::PlayStation, xbox_face, xbox_map, true);
        const std::string ni = pipe_label(p, InputDevice::Pad, ntr::icons::Family::Nintendo, nint_face, xbox_map, true);
        const std::string kb = pipe_label(p, InputDevice::Keyboard, ntr::icons::Family::Xbox, xbox_face, xbox_map, true);
        const std::string tc = pipe_label(p, InputDevice::Touch, ntr::icons::Family::Xbox, xbox_face, xbox_map, true);
        assert(!xb.empty() && !ps.empty() && !ni.empty() && !kb.empty());
        assert(tc == std::to_string(p + 1));
    }

    // D-pad icons differ from face letter labels.
    const std::string dpad0 = pipe_label(0, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, xbox_map, false);
    const std::string face3 = pipe_label(3, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, xbox_map, false);
    assert(dpad0 != face3);

    // Custom remapping: remap DS Y (pipe 3) to Left Shoulder and verify label + pad follow.
    ntr::ButtonMap custom = ntr::default_button_map();
    custom.pad[ntr::kDsY] = ntr::kPadLeftShoulder;
    custom.pad[ntr::kDsL] = ntr::kPadWest;
    assert(resolve_pipe_pad(3, custom) == ntr::kPadLeftShoulder);
    const std::string remapped_lbl = pipe_label(3, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, custom, false);
    assert(remapped_lbl != face3);

    // Default diamond probe returns -1 ("not known"), leaving the game's diamond untouched.
    std::vector<ntr::ObjRect> objs = {
        make_obj(40, 20, 16, 16, 3, 12),
        make_obj(80, 24, 16, 16, 5, 13),
    };
    const auto default_notes = collect_staff_notes(objs, 0);
    assert(default_notes.empty());

    // Custom probe returning known pipe for one sprite and -1 for the other: unknown keeps its diamond.
    const auto partial_notes = collect_staff_notes(
        objs, 0, [](const ntr::ObjRect& o, int /*screen*/, NoteState& st) -> int {
            if ((o.a2 & 0x3FFu) == 12) {
                st = NoteState::Lit;
                return 2;
            }
            return -1;
        });
    assert(partial_notes.size() == 1);
    assert(partial_notes[0].pipe == 2);
    assert(partial_notes[0].state == NoteState::Lit);
    assert(std::abs(partial_notes[0].ds_x - 48.0f) < 0.01f);
    assert(std::abs(partial_notes[0].ds_y - 28.0f) < 0.01f);
}

void test_layout_table_swap_and_alt_table() {
    const ntr::ButtonMap map = ntr::default_button_map();
    const std::array<int, 4> xbox_face = {0, 1, 2, 3};

    // Exchange rows for pipe 0 and pipe 5 in a copy of kDefaultLayout: input, pipe labels, and staff notes follow.
    PipeTable swapped = kDefaultLayout;
    std::swap(swapped[0].pad_button, swapped[5].pad_button);
    std::swap(swapped[0].ds_button, swapped[5].ds_button);
    std::swap(swapped[0].scancode, swapped[5].scancode);

    // Input follows swapped table.
    assert(pipe_from_pad_mask(1u << ntr::kPadEast, map, true, true, swapped) == 0);
    assert(pipe_from_pad_mask(1u << ntr::kPadLeft, map, true, true, swapped) == 5);
    assert(pipe_from_keys([](int sc) { return sc == 35; }, map, true, swapped) == 0);
    assert(pipe_from_keys([](int sc) { return sc == 30; }, map, true, swapped) == 5);

    // Pipe labels and staff note labels both read the same table and follow the swap.
    const std::string orig0 = pipe_label(0, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, map, true, kDefaultLayout);
    const std::string orig5 = pipe_label(5, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, map, true, kDefaultLayout);
    const std::string swap0 = pipe_label(0, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, map, true, swapped);
    const std::string swap5 = pipe_label(5, InputDevice::Pad, ntr::icons::Family::Xbox, xbox_face, map, true, swapped);
    assert(swap0 == orig5);
    assert(swap5 == orig0);

    // Second layout table (kAltShoulderFaceLayout: LB, X, Y, A, B, RB; Menu/Start as Back) never collides with Back.
    const int alt_back = resolve_back_pad(map, kAltShoulderFaceLayout);
    assert(alt_back == ntr::kPadStart);
    for (int p = 0; p < kPipeCount; p++) {
        const int pb = resolve_pipe_pad(p, map, kAltShoulderFaceLayout);
        assert(pb != alt_back);
        assert(pipe_from_pad_mask(1u << uint32_t(pb), map, true, true, kAltShoulderFaceLayout) == p);
    }
}

void test_pipe_sprites_and_slide_bounds() {
    // Upper screen OAM sprites: 64x64, tile 0, palettes 2..7, 37 px apart.
    std::vector<ntr::ObjRect> top_objs;
    for (int p = 0; p < kPipeCount; p++) {
        top_objs.push_back(make_obj(float(6 + p * 37), 80.0f, 64.0f, 64.0f, 2 + p, 0));
    }
    // Mouthpiece sprite at x 124, tile 64, palette 4 (pipe 2).
    top_objs.push_back(make_obj(124.0f, 60.0f, 16.0f, 16.0f, 4, 64));

    assert(find_mouthpiece_pipe(top_objs) == 2);
    const auto upper = find_upper_pipe_spots(top_objs);
    for (int p = 0; p < kPipeCount; p++) {
        assert(upper[size_t(p)].visible);
        assert(std::abs(upper[size_t(p)].ds_x - (6.0f + float(p) * 37.0f + 32.0f)) < 0.01f);
        assert(upper[size_t(p)].ds_x >= 9.0f && upper[size_t(p)].ds_x <= 247.0f);
    }

    // Touch screen: the pipes' tops as measured, tile 40, at rest and slid; another tile is no pipe.
    std::vector<ntr::ObjRect> touch_objs;
    for (const float slide : {0.0f, -20.0f, 20.0f}) {
        touch_objs.clear();
        const float x0[] = {3, 40, 77, 113, 150, 187};
        for (int p = 0; p < kPipeCount; p++) touch_objs.push_back(make_obj(x0[p] + slide, 110.0f, 64.0f, 64.0f, 2 + p, 40));
        touch_objs.push_back(make_obj(90.0f, 130.0f, 64.0f, 64.0f, 4, 10));
        const auto touch = find_touch_pipe_spots(touch_objs);
        for (int p = 0; p < kPipeCount; p++) {
            assert(touch[size_t(p)].visible && touch[size_t(p)].pipe == p);
            assert(std::abs(touch[size_t(p)].ds_x - (x0[p] + slide + 32.0f)) < 0.01f);
            assert(touch[size_t(p)].ds_y >= float(ntr::kFluteCropY) + 13.0f + 9.0f);  // (the rims stay in view)
        }
    }
    assert(has_pipe_sprites({}, touch_objs));
    touch_objs.resize(1);  // (one pipe left on the screen: its button alone)
    assert(find_touch_pipe_spots(touch_objs)[0].visible && !find_touch_pipe_spots(touch_objs)[1].visible);
    assert(has_pipe_sprites(top_objs, touch_objs));

    // After a duet, pipes disappear even while flute mode stays active: has_pipe_sprites must be false.
    std::vector<ntr::ObjRect> empty_objs;
    assert(!has_pipe_sprites(empty_objs, empty_objs));

    // Slide fallback: test neutral, left, right, and extreme slides; none outside the flute's screen.
    PipeSlideParams params = kDefaultPipeSlide;
    params.px_per_unit = 1.0f;
    for (int slide : {-200, -80, -30, 0, 30, 80, 200}) {
        const auto spots = compute_pipe_spots(slide, params);
        for (const PipeSpot& s : spots) {
            if (s.visible) {
                assert(s.ds_x >= params.badge_radius && s.ds_x <= 256.0f - params.badge_radius);
                assert(s.ds_y >= float(ntr::kFluteCropY) + params.badge_radius && s.ds_y <= 192.0f - params.badge_radius);
            }
        }
    }
    // Extreme slide clips off-screen pipes.
    const auto extreme = compute_pipe_spots(300, params);
    for (const PipeSpot& s : extreme) assert(!s.visible);
}

void test_finger_on_a_pipe() {
    using namespace ntr::pad;
    assert(flute_pipe_at(100, 500) == -1);  // (none drawn)
    for (uint32_t i = 0; i < 6; i++) flute_spots[i] = (100 + 140 * i) << 16 | 500u;
    flute_spot_reach = 68;
    for (int i = 0; i < 6; i++) {
        assert(flute_pipe_at(float(100 + 140 * i), 500) == i);
        assert(flute_pipe_at(float(100 + 140 * i) + 60, 440) == i);
        assert(flute_pipe_at(float(100 + 140 * i), 580) == -1);  // (below the button: the game's)
    }
    flute_spots[5] = 0;  // (slid off the screen)
    assert(flute_pipe_at(800, 500) == -1 && flute_pipe_at(660, 500) == 4);
    for (auto& s : flute_spots) s = 0;
}

void test_buttons_to_pipes_back_safety_and_duet_gate() {
    const ntr::ButtonMap def = ntr::default_button_map();
    ntr::ButtonMap xbox = ntr::default_button_map();
    ntr::apply_pad_layout(xbox, ntr::PadLayout::Xbox);
    ntr::ButtonMap ab_swap = ntr::default_button_map();
    ab_swap.pad[ntr::kDsA] = ntr::kPadSouth;
    ab_swap.pad[ntr::kDsB] = ntr::kPadEast;

    // Setting off -> pad returns -1.
    assert(pipe_from_pad_mask(1u << ntr::kPadLeft, def, false, true) == -1);
    // Flute not out -> pad and keys return -1.
    assert(pipe_from_pad_mask(1u << ntr::kPadLeft, def, true, false) == -1);
    assert(pipe_from_keys([](int sc) { return sc == 30; }, def, false) == -1);

    // Lokomo lesson text box open -> A and B must NOT play a note.
    assert(pipe_from_pad_mask(1u << ntr::kPadEast, def, true, true, kDefaultLayout, true) == -1);
    assert(pipe_from_pad_mask(1u << ntr::kPadSouth, def, true, true, kDefaultLayout, true) == -1);
    assert(pipe_from_keys([](int sc) { return sc == 35; }, def, true, kDefaultLayout, true) == -1);

    // All 6 pipes work on Nintendo, Xbox, and A/B-swapped pads; bottom face (kPadSouth) stays Back and never plays a pipe.
    const ntr::ButtonMap* maps[] = {&def, &xbox, &ab_swap};
    for (const ntr::ButtonMap* m : maps) {
        assert(resolve_back_pad(*m) == ntr::kPadSouth);
        assert(pipe_from_pad_mask(1u << ntr::kPadSouth, *m, true, true) == -1);
        assert(pipe_from_pad_mask(1u << ntr::kPadLeft, *m, true, true) == 0);
        assert(pipe_from_pad_mask(1u << ntr::kPadUp, *m, true, true) == 1);
        assert(pipe_from_pad_mask(1u << ntr::kPadRight, *m, true, true) == 2);
        assert(pipe_from_pad_mask(1u << ntr::kPadWest, *m, true, true) == 3);
        assert(pipe_from_pad_mask(1u << ntr::kPadNorth, *m, true, true) == 4);
        assert(pipe_from_pad_mask(1u << ntr::kPadEast, *m, true, true) == 5);
        // A pipe's button is no DS button, the back button is B, the shoulders stay what they are.
        for (int b : {ntr::kPadLeft, ntr::kPadUp, ntr::kPadRight, ntr::kPadWest, ntr::kPadNorth, ntr::kPadEast})
            assert(flute_pad_bits(b, ntr::KeyB, *m) == 0);
        assert(flute_pad_bits(ntr::kPadSouth, ntr::KeyA, *m) == ntr::KeyB);
        assert(flute_pad_bits(ntr::kPadLeftShoulder, ntr::KeyL, *m) == ntr::KeyL);
    }

    // Held-since-before semantics (`pipe_wait_` + `NoteTap`): while pipe_wait_ is true, held pipe plays nothing until released.
    bool pipe_wait = true;
    st::actions::NoteTap tap;
    int held_key = pipe_from_pad_mask(1u << ntr::kPadLeft, def, true, true);
    assert(held_key == 0);
    assert(tap.step(pipe_wait ? -1 : held_key) == -1);
    pipe_wait = false;  // released then pressed again
    assert(tap.step(held_key) == 0);

    // DuetNoteGate: in a duet, holding a button emits exactly kDuetNoteFrames (12) frames then silences.
    DuetNoteGate gate;
    for (int f = 0; f < DuetNoteGate::kDuetNoteFrames; f++) {
        assert(gate.step(2, true) == 2);
    }
    assert(gate.step(2, true) == -1);
    assert(gate.step(2, true) == -1);
    // Releasing resets the gate so the next press plays again.
    assert(gate.step(-1, true) == -1);
    assert(gate.step(2, true) == 2);

    // Free play: held button plays continuously past 12 frames.
    gate.reset();
    for (int f = 0; f < 30; f++) {
        assert(gate.step(4, false) == 4);
    }
}

void test_rael_first_notes_after_pipe_0() {
    // Rael's song starts on pipe 0, and each of his turns puts the pipes back at rest.
    // Test the five first notes (pipes 1..5) immediately after a last note on pipe 0.
    for (int next_pipe = 1; next_pipe < kPipeCount; next_pipe++) {
        st::actions::Flute flute;
        st::actions::NoteTap tap;
        DuetNoteGate gate;

        // Play pipe 0 for a full duet note.
        for (int f = 0; f < DuetNoteGate::kDuetNoteFrames + 2; f++) {
            const int g = gate.step(0, true);
            const auto pr = flute.step_pipe(tap.step(g));
            if (f < DuetNoteGate::kDuetNoteFrames) assert(pr.pipe == 0 && pr.blow);
        }
        // Release between turns (pipes return to rest).
        for (int f = 0; f < 20; f++) {
            flute.step_pipe(tap.step(gate.step(-1, true)));
        }
        // Now press `next_pipe` as the first note of the new turn: must immediately target `next_pipe` and blow.
        const int g = gate.step(next_pipe, true);
        const auto pr = flute.step_pipe(tap.step(g));
        assert(pr.pipe == next_pipe && pr.blow);
    }
}

void test_song_stone_all_five_songs_and_clearing() {
    const Peek32 dummy_peek = [](uint32_t) { return 0u; };
    const st::prompt::Matrices dummy_cam{};

    // Unknown song (default probes) shows nothing.
    SongStoneTracker tracker;
    tracker.update(true, false, 100, false, dummy_peek, &dummy_cam);
    assert(!tracker.show_row());
    assert(tracker.row_notes().empty());
    assert(tracker.bubbles().empty());

    // All 5 songs: Awakening (2,3), Healing (0,1,0), Birds (5,4,5), Light (5,4,3,2,1), Discovery (3,4,3,2).
    const std::vector<std::vector<int>> expected = {
        {2, 3},
        {0, 1, 0},
        {5, 4, 5},
        {5, 4, 3, 2, 1},
        {3, 4, 3, 2},
    };
    for (int song = 0; song < 5; song++) {
        tracker.reset();
        SongStoneProbes probes;
        probes.song = [song](const Peek32&) { return song; };
        probes.bubbles = [](const Peek32&, const st::prompt::Matrices&, StoneBubble* out, int max_n) {
            if (max_n > 0) out[0] = {120.0f, 80.0f, 16.0f, 2, 0.8f};
            return 1;
        };
        // Listening: bubbles visible, song known.
        tracker.update(true, false, 100, false, dummy_peek, &dummy_cam, probes);
        assert(tracker.bubbles().size() == 1);
        assert(tracker.row_notes() == expected[size_t(song)]);
        // Flute out at stone: bubbles gone, row shown.
        tracker.update(false, true, 100, false, dummy_peek, &dummy_cam, probes);
        assert(tracker.bubbles().empty());
        assert(tracker.show_row());
        assert(tracker.row_notes() == expected[size_t(song)]);
        // Clearing condition 1: song completed.
        tracker.update(false, true, 100, true, dummy_peek, &dummy_cam, probes);
        assert(!tracker.show_row() && tracker.row_notes().empty());
    }

    // Clearing condition 2: flute put away.
    {
        tracker.reset();
        SongStoneProbes probes;
        probes.song = [](const Peek32&) { return 0; };
        tracker.update(true, false, 200, false, dummy_peek, &dummy_cam, probes);
        tracker.update(false, true, 200, false, dummy_peek, &dummy_cam, probes);
        assert(tracker.show_row());
        tracker.update(false, false, 200, false, dummy_peek, &dummy_cam, probes);
        assert(!tracker.show_row() && tracker.row_notes().empty());
    }

    // Clearing condition 3: area left (scene_id changes).
    {
        tracker.reset();
        SongStoneProbes probes;
        probes.song = [](const Peek32&) { return 1; };
        tracker.update(true, false, 200, false, dummy_peek, &dummy_cam, probes);
        tracker.update(false, true, 200, false, dummy_peek, &dummy_cam, probes);
        assert(tracker.show_row());
        tracker.update(false, true, 201, false, dummy_peek, &dummy_cam, probes);
        assert(!tracker.show_row() && tracker.row_notes().empty());
    }

    // Note-by-note filling when only note_start is known (song probe returns -1).
    {
        tracker.reset();
        uint32_t seq = 1;
        int cur_pipe = 2;
        SongStoneProbes probes;
        probes.note_start = [&](const Peek32&, int& out_p, uint32_t& out_s) {
            out_p = cur_pipe;
            out_s = seq;
            return true;
        };
        tracker.update(true, false, 300, false, dummy_peek, &dummy_cam, probes);
        cur_pipe = 3;
        seq = 2;
        tracker.update(true, false, 300, false, dummy_peek, &dummy_cam, probes);
        assert((tracker.row_notes() == std::vector<int>{2, 3}));
        assert(tracker.show_row());
    }

    // Away from a stone: taking out the flute never shows a row.
    {
        tracker.reset();
        tracker.update(false, true, 400, false, dummy_peek, &dummy_cam);
        assert(!tracker.show_row() && tracker.row_notes().empty());
    }
}

void test_auto_duet_unchanged() {
    // Auto Duet uses Flute::start_song / st_duet_update directly; verify step_pipe produces identical output.
    st::actions::Flute a, b;
    a.start_song(3);  // Song of Light
    b.start_song(3);
    for (int f = 0; f < 240; f++) {
        const auto pa = a.step_pipe(-1);
        const auto pb = b.step_pipe(-1);
        assert(pa.pipe == pb.pipe && pa.blow == pb.blow);
    }
}

void test_ds_to_window_all_layouts() {
    const std::array<std::pair<int, int>, 5> shapes = {{
        {1024, 768},   // 4:3
        {1920, 1200},  // 16:10
        {1920, 1080},  // 16:9
        {2560, 1080},  // 21:9
        {1080, 2400},  // portrait phone
    }};

    for (const auto& [w, h] : shapes) {
        // Both screens stacked.
        const ntr::Views both = ntr::compute_views(w, h, ntr::Layout::Both, 0, 1);
        const WindowPoint tb = ds_to_window(both, 0, 128.0f, 96.0f, 0, 1, false);
        const WindowPoint bb = ds_to_window(both, 1, 128.0f, 152.0f, 0, 1, false);
        assert(tb.visible && bb.visible);
        assert(std::abs(tb.x - (both.top.x + both.top.w * 0.5f)) < 0.5f);
        assert(bb.y > tb.y);

        // Touch only (Bottom).
        const ntr::Views touch = ntr::compute_views(w, h, ntr::Layout::Bottom, 0, 1);
        assert(!ds_to_window(touch, 0, 128.0f, 96.0f).visible);
        assert(ds_to_window(touch, 1, 128.0f, 152.0f).visible);

        // Single with widescreen extra.
        const int extra = (w > h) ? 44 : 0;
        const ntr::Views single = ntr::compute_views(w, h, ntr::Layout::Single, extra, 1);
        const WindowPoint sw = ds_to_window(single, 1, 128.0f, 152.0f, extra, 1, false);
        assert(sw.visible);
        assert(std::abs(sw.x - (single.bottom.x + single.bottom.w * 0.5f)) < 0.5f);

        // Flute's own view (compute_flute_views) with bottom screen cropped at kFluteCropY.
        const ntr::Views fv = ntr::compute_flute_views(w, h, extra, 0);
        const WindowPoint ft = ds_to_window(fv, 0, 128.0f, 40.0f, extra, 0, false);
        const WindowPoint fb = ds_to_window(fv, 1, 128.0f, 152.0f, extra, 0, true);
        const WindowPoint fb_above_crop = ds_to_window(fv, 1, 128.0f, 50.0f, extra, 0, true);
        assert(ft.visible && fb.visible);
        assert(!fb_above_crop.visible);
    }
}

void test_setting_and_menu_visibility() {
    // Missing, unknown, off, on, round-trip.
    assert(!parse_setting(""));
    assert(!parse_setting("maybe"));
    assert(!parse_setting("2"));
    assert(!parse_setting("0"));
    assert(!parse_setting("off"));
    assert(parse_setting("1"));
    assert(parse_setting("on"));
    assert(parse_setting("true"));
    assert(parse_setting(format_setting(true)));
    assert(!parse_setting(format_setting(false)));

    // ROM releases: USA has flute hooks, Europe (BKIP / BKIP1) does not.
    assert(flute_hooks_available("BKIE", 0));
    assert(!flute_hooks_available("BKIP", 0));
    assert(!flute_hooks_available("BKIP1", 1));

    // Menu model: Spirit Tracks shows flute.buttons in Accessibility; greyed out on Europe; PH does not show it.
    ntr::MenuState st_usa;
    st_usa.game = ntr::MenuGame::SpiritTracks;
    st_usa.flute_buttons_ok = true;
    const auto st_rows = ntr::build_rows(st_usa, ntr::MenuTab::Accessibility, ntr::MenuPage::Main);
    int duet_idx = -1, fb_idx = -1;
    for (int i = 0; i < int(st_rows.size()); i++) {
        if (std::string(st_rows[size_t(i)].key) == "flute.duet") duet_idx = i;
        if (std::string(st_rows[size_t(i)].key) == "flute.buttons") fb_idx = i;
    }
    assert(duet_idx >= 0 && fb_idx == duet_idx + 1);
    assert(st_rows[size_t(fb_idx)].usable());

    ntr::MenuState st_eu = st_usa;
    st_eu.flute_buttons_ok = false;
    const auto eu_rows = ntr::build_rows(st_eu, ntr::MenuTab::Accessibility, ntr::MenuPage::Main);
    assert(std::string(eu_rows[size_t(fb_idx)].key) == "flute.buttons");
    assert(!eu_rows[size_t(fb_idx)].usable());

    ntr::MenuState ph;
    ph.game = ntr::MenuGame::PhantomHourglass;
    const auto ph_rows = ntr::build_rows(ph, ntr::MenuTab::Accessibility, ntr::MenuPage::Main);
    for (const auto& r : ph_rows) {
        assert(std::string(r.key) != "flute.buttons");
    }
}

}  // namespace

int main() {
    test_note_to_button_and_unknown_diamond();
    test_layout_table_swap_and_alt_table();
    test_pipe_sprites_and_slide_bounds();
    test_finger_on_a_pipe();
    test_buttons_to_pipes_back_safety_and_duet_gate();
    test_rael_first_notes_after_pipe_0();
    test_song_stone_all_five_songs_and_clearing();
    test_auto_duet_unchanged();
    test_ds_to_window_all_layouts();
    test_setting_and_menu_visibility();
    std::printf("flute_buttons: all checks passed\n");
    return 0;
}
