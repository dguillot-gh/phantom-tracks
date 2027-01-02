#include "launcher_ux_logic.hpp"
#undef NDEBUG  // a Release ctest must still run the assertions
#include <cassert>
#include <cmath>
#include <cstdio>
int main() {
    using namespace ntr::launcher_ux;
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    // PC layout: the sidebar, and the scene whole in its own aspect.
    assert(near(kRailW, 220) && near(kMainX, 248) && near(kDesignW, 1280) && near(kDesignH, 720));
    assert(near(kHomeSceneH, 475.2));
    {   // 2000x1440 in the home panel: the whole panel, nothing cropped
        const RectD r = contain_rect(kSceneW, kSceneH, {248, 92, kHomeSceneW, kHomeSceneH});
        assert(near(r.x, 248) && near(r.y, 92) && near(r.w, 660) && near(r.h, 475.2));
    }
    {   // a wide box contains instead of cover-cropping the top off
        const RectD r = contain_rect(kSceneW, kSceneH, {0, 0, 1000, 360});
        assert(near(r.h, 360) && near(r.w, 500) && near(r.x, 250) && near(r.y, 0));
    }
    {   // the continue picture's bottom screen (256x192) fits whole too
        const RectD r = contain_rect(256, 192, {248, 92, 660, 475.2});
        assert(r.w <= 660 && near(r.h, 475.2) && near(r.w / r.h, 256.0 / 192));
    }
    {   // a note too long for its card: lines broken at spaces, a long file name inside, the last line keeps the rest
        const auto w = [](const std::string& t) { return double(t.size()); };
        using L = std::vector<std::string>;
        assert(wrap_lines("short", 10, 2, w) == L{"short"} && wrap_lines("", 10, 2, w).empty());
        assert((wrap_lines("one two three", 8, 2, w) == L{"one two", "three"}));
        assert((wrap_lines("one two", 3, 2, w) == L{"one", "two"}));
        assert((wrap_lines("one two three four", 8, 2, w) == L{"one two", "three four"}));
        assert((wrap_lines("abcdefghij kl", 6, 3, w) == L{"abcdef", "ghij", "kl"}));
        assert((wrap_lines("a\xC3\xA9\xC3\xA9", 2, 9, w) == L{"a", "\xC3\xA9", "\xC3\xA9"}));
        assert((wrap_lines("abc", 0, 9, w) == L{"a", "b", "c"}));
    }
    {   // Esc can never loop. The reported steps: Home > Settings > Launcher
        // options (sidebar) > Settings (sidebar), then Esc repeatedly. It used
        // to bounce between Settings and Options for ever.
        PageNav n;
        n.side(1); assert(n.page == 1);
        n.options(); assert(n.page == 5 && n.options_from == 0);  // never back to a sidebar page
        n.side(1); assert(n.page == 1 && n.return_page == 5);
        n.back(); assert(n.page == 5);
        n.back(); assert(n.page == 0);
        // The same hop from a game's page keeps that page, then Home.
        PageNav d; d.game(); d.side(1); d.options(); d.side(1);
        assert(d.page == 1 && d.return_page == 5 && d.options_from == 4);
        d.back(); assert(d.page == 5);
        d.back(); assert(d.page == 4);
        d.back(); assert(d.page == 0);
        // About in place of Settings, and Options opened first: the chain back
        // through Options is kept, the sidebar hops add no step of their own.
        PageNav a; a.side(2); a.options(); a.side(2);
        a.back(); assert(a.page == 5);
        a.back(); assert(a.page == 0);
        PageNav o; o.game(); o.options(); o.side(1); o.side(2); o.options(); o.side(1);
        assert(o.options_from == 4 && o.return_page == 5);
        o.back(); assert(o.page == 5);
        o.back(); assert(o.page == 4);
        // The controller map goes back to its opener, and leaving it by the
        // sidebar cannot make a loop either.
        PageNav m; m.side(1); m.map(); m.back(); assert(m.page == 1);
        m.back(); assert(m.page == 0);
        PageNav e; e.game(); e.map(); e.options(); e.side(1);
        assert(e.options_from == 4);
        e.back(); assert(e.page == 5);
        e.back(); assert(e.page == 4);
        PageNav f; f.side(1); f.map(); f.options(); f.side(1);
        f.back(); assert(f.page == 5);
        f.back(); assert(f.page == 0);
        // Boss Rush (page 6, opened from Home): Back is Home, and Settings, About and Options reached from it go back to Home.
        PageNav b; b.page = 6; b.back(); assert(b.page == 0);
        PageNav g; g.game(); g.side(1); g.home(); g.page = 6; g.side(1); assert(g.page == 1);
        g.back(); assert(g.page == 0);
        PageNav h; h.game(); h.options(); h.home(); h.page = 6; h.options(); assert(h.page == 5 && h.options_from == 0);
        h.back(); assert(h.page == 0);
        // Every sequence of seven moves the launcher allows (Details only from
        // Home, the map only from Settings or a game's page, the sidebar from
        // anywhere): Esc is home within four presses, and Options only ever
        // points at Home or a game's page.
        for (int seq = 0; seq < 279936; seq++) {  // 6 moves, 7 deep
            PageNav p;
            for (int s = seq, step = 0; step < 7; step++, s /= 6) {
                const int move = s % 6;
                if (move == 0) p.home();
                else if (move == 1) { if (p.page == 0) p.game(); }
                else if (move == 2) p.options();
                else if (move == 3) p.side(1);
                else if (move == 4) p.side(2);
                else if (p.page == 1 || p.page == 4) p.map();
                assert(p.options_from == 0 || p.options_from == 4);
            }
            for (int i = 0; i < 4 && p.page != 0; i++) p.back();
            assert(p.page == 0);
        }
    }
    // The intro plays on every open: a fresh process shows it whatever the
    // retired splash_seen key says, a view rebuild does not repeat it, and
    // Replay asks again on purpose.
    assert(intro_on_open(false, false, false) && intro_on_open(false, false, true));
    assert(!intro_on_open(true, false, true) && !intro_on_open(true, false, false));
    assert(intro_on_open(true, true, true));
    // Intro boundaries (round 2): one real 180 turn, settle, seam, parting.
    assert(near(splash_state(0, false).mark_alpha, 0));
    assert(near(splash_state(.38, false).angle_deg, 0));
    assert(std::abs(splash_state(.73, false).angle_deg - 90) < 1);
    assert(near(splash_state(1.08, false).angle_deg, 180));
    assert(splash_state(1.20, false).angle_deg > 180);  // damped overshoot
    assert(near(splash_state(1.28, false).settle, 1) && splash_state(1.30, false).bloom > 0);
    assert(near(splash_state(.95, false).rails_p, 0) && near(splash_state(1.45, false).rails_p, 1));
    assert(near(splash_state(1.48, false).title_alpha, 1));
    assert(near(splash_state(2.32, false).seam_p, 0) && near(splash_state(2.52, false).seam_p, 1));
    assert(near(splash_state(2.48, false).part_p, 0) && near(splash_state(3.00, false).part_p, 1));
    assert(near(splash_state(2.72, false).title_alpha, 0) && near(splash_state(2.98, false).mark_alpha, 0));
    SplashClock c; assert(near(splash_state(2.00, false).title_alpha, 1) && near(splash_state(2.00, false).seam_p, 0));  // dwell
    SplashClock c2; (void)c2; assert(near(c.duration(), 3.00));
    assert(!c.step(0.5, true) && c.skip_at < 0);       // held at launch is not a skip
    assert(!c.step(0.1, false) && !c.step(0.1, true) && c.skip_at > 0);
    assert(near(c.shown_t(), c.skip_at) && c.step(0.2, false));  // 150 ms skip fade
    SplashClock r; r.fade_only = true; assert(near(r.duration(), 1.70));
    assert(near(splash_state(0, true).part_p, 0) && near(splash_state(1.70, true).midnight_alpha, 0));
    assert(splash_state(.6, true).mark_alpha > .9 && near(splash_state(.6, true).seam_p, 0));
    // Per-game music: independent keys, stored by sequence number, own WAVs.
    const std::vector<int> ph{11, 22, 33}, st{44, 55};
    const std::vector<std::string> files{"mine.wav"};
    assert(music_key("ph") != music_key("st"));
    assert(parse_music_choice("", ph, files).track == 0);
    assert(parse_music_choice("off", ph, files).track == -1);
    assert(parse_music_choice("track 33", ph, files).track == 2);
    assert(parse_music_choice("track 33", st, files).track == 0);  // unknown for that game: title
    assert(format_music_choice({2, ""}, ph) == "track 33");
    assert(parse_music_choice("file mine.wav", ph, files).file == "mine.wav");
    assert(parse_music_choice("file gone.wav", ph, files).file.empty());
    assert(music_row_index({-1, ""}, ph, files) == 0 && music_row_index({0, ""}, ph, files) == 1);
    assert(music_row_index({2, ""}, ph, files) == 3 && music_row_index({0, "mine.wav"}, ph, files) == 4);
    assert(music_choice_for_row(4, ph, files).file == "mine.wav");
    assert(music_choice_for_row(0, ph, files).track == -1);
    assert(near(volume_gain(8), .64) && near(volume_gain(10), 1) && near(volume_gain(0), 0));
    assert(continue_picture_key("ph") != continue_picture_key("st"));
    // Stop on launch: a late one-shot render cannot resurrect.
    ShotGate g; const uint64_t asked = g.begin(); assert(g.accept(asked));
    g.invalidate();  // music.stop() before the game spawns
    assert(!g.accept(asked) && g.accept(g.begin()));
    assert(picture_current(1000, 1500) && !picture_current(1000, 2000));
    // Continue picture choice: resume.png is what the PC games write; a
    // stale bottom capture never shadows it, the newest current one wins.
    assert(choose_continue_picture(1000, -1, 1002) == 2);
    assert(choose_continue_picture(1000, 1001, -1) == 1);
    assert(choose_continue_picture(10000, 1000, 10002) == 2);   // stale bottom, fresh resume.png
    assert(choose_continue_picture(1000, 900, 1002) == 2);       // both current, resume.png newer
    assert(choose_continue_picture(1000, 1002, 1002) == 1);      // tie: the dedicated capture
    assert(choose_continue_picture(10000, 1000, 2000) == 0);     // nothing current: the scene
    assert(choose_continue_picture(1000, -1, -1) == 0);
    // The cache key is path + mtime + size, never the path alone: quitting a
    // game rewrites the same path, and that must be a miss.
    const PictureStamp was{"states/resume.png", 1000, 5000, true};
    assert(picture_cache_current(was, was));
    assert(!picture_cache_current(was, {"states/resume.png", 2000, 5000, true}));  // new mtime, same size
    assert(!picture_cache_current(was, {"states/resume.png", 1000, 6000, true}));  // new size
    assert(!picture_cache_current(was, {"states/resume.png", 0, 0, false}));       // gone
    assert(!picture_cache_current(was, {"other/resume.png", 1000, 5000, true}));
    assert(clamp_sounds(9) == 2 && clamp_sounds(-1) == 0);
    // The launch jingle: the only launcher sound, on Play/Continue and
    // nowhere else. One row over two stored keys, the same names in both
    // games from each game's own archive, and the wait is the real length
    // under a cap with headroom.
    assert(clamp_launch_sound(0) == kLaunchPuzzle && clamp_launch_sound(5) == kLaunchOff);
    assert(clamp_launch_sound(-1) == kLaunchPuzzle && clamp_launch_sound(99) == kLaunchPuzzle);
    assert(launch_jingle_wanted(1, kLaunchPuzzle, true) && launch_jingle_wanted(2, kLaunchGem, true));
    assert(!launch_jingle_wanted(0, kLaunchPuzzle, true));   // sounds off: no delay
    assert(!launch_jingle_wanted(1, kLaunchOff, true) && !launch_jingle_wanted(2, kLaunchOff, true));
    assert(!launch_jingle_wanted(1, kLaunchPuzzle, false));  // no ROM: silence
    // The derived row, full migration table. Missing keys read as the
    // callers' defaults: launcher_sounds 0, launch_sound 0 (the puzzle).
    assert(launch_row_choice(0, 0) == kLaunchOff);            // fresh install: Off
    assert(launch_row_choice(0, kLaunchPuzzle) == kLaunchOff);
    assert(launch_row_choice(0, kLaunchGem) == kLaunchOff);   // sounds off wins, any choice
    assert(launch_row_choice(0, kLaunchOff) == kLaunchOff);
    assert(launch_row_choice(1, 0) == kLaunchPuzzle);         // on, launch_sound missing
    assert(launch_row_choice(2, 0) == kLaunchPuzzle);         // legacy test mode, missing: puzzle
    for (int sounds : {1, 2})
        for (int c : {kLaunchPuzzle, kLaunchItem, kLaunchSmallItem, kLaunchHeart, kLaunchGem})
            assert(launch_row_choice(sounds, c) == c);         // on or legacy: that sound
    assert(launch_row_choice(1, kLaunchOff) == kLaunchOff);
    assert(launch_row_choice(2, kLaunchOff) == kLaunchOff);
    assert(launch_row_choice(1, 99) == kLaunchPuzzle);        // unknown choice: puzzle
    assert(launch_row_choice(1, -1) == kLaunchPuzzle);
    assert(launch_row_choice(9, kLaunchGem) == kLaunchGem);   // unknown sounds clamps to legacy on
    assert(launch_row_choice(-1, kLaunchGem) == kLaunchOff);  // and below zero to off
    assert(launch_jingle_wanted(2, 0, true));                  // legacy config still jingles
    assert(!launch_jingle_wanted(0, kLaunchGem, true));
    assert(launch_sequence("ph", kLaunchPuzzle) == -1 && launch_sequence("st", kLaunchOff) == -1);
    assert(launch_sequence("ph", kLaunchItem) == 40 && launch_sequence("ph", kLaunchSmallItem) == 41);
    assert(launch_sequence("ph", kLaunchHeart) == 45 && launch_sequence("ph", kLaunchGem) == 46);
    assert(launch_sequence("st", kLaunchItem) == 100 && launch_sequence("st", kLaunchSmallItem) == 101);
    assert(launch_sequence("st", kLaunchHeart) == 103 && launch_sequence("st", kLaunchGem) == 106);
    assert(launch_jingle_ms(32000LL * 2 * 1308 / 1000, 32000, 2) == 1308);
    assert(launch_jingle_ms(32000LL * 2 * 3300 / 1000, 32000, 2) == 3300);  // the gem, whole
    assert(launch_jingle_ms(32000LL * 2 * 10, 32000, 2) == 4500);
    assert(launch_jingle_ms(0, 32000, 2) == 0);
    // The launch waits a head start, never the sound: the puzzle and the
    // gem both launch after the same short moment and ring out over the
    // game. A sound shorter than the head start is not padded, and
    // nothing unusable waits at all.
    assert(launch_head_start_ms(1308) == 200 && launch_head_start_ms(3300) == 200);
    assert(launch_head_start_ms(4500) == 200 && launch_head_start_ms(120) == 120);
    assert(launch_head_start_ms(0) == 0 && launch_head_start_ms(-1) == 0);
    // Home layout: Android's naming and default, suite two games only.
    assert(clamp_layout(0) == 0 && clamp_layout(1) == 1 && clamp_layout(2) == 0 && clamp_layout(-1) == 0);
    assert(side_by_side(kDefaultLayout, true, 2) && !side_by_side(kDefaultLayout, true, 1));
    assert(!side_by_side(0, true, 2) && side_by_side(1, true, 2));
    assert(!side_by_side(1, true, 1) && !side_by_side(1, false, 2) && !side_by_side(1, true, 3));
    // The seam: 770/510 at mid height, slant 0.16 right per unit up.
    assert(near(picker_seam_mid(0), 770) && near(picker_seam_mid(1), 510) && near(picker_seam_mid(.5), 640));
    assert(near(picker_seam_x(0, 360), 770) && near(picker_seam_x(0, 0), 770 + 57.6));
    assert(near(picker_seam_x(0, 720), 770 - 57.6) && near(picker_seam_x(1, 0), 510 + 57.6));
    assert(picker_hit(0, 769, 360) == 0 && picker_hit(0, 771, 360) == 1);
    assert(picker_hit(0, 800, 0) == 0 && picker_hit(0, 800, 720) == 1);  // the slant decides
    // 0.28 s travel, retargeting from the actual seam; reduced lands at once.
    assert(near(picker_raw(0, 1, 0, false), 0) && near(picker_raw(0, 1, .14, false), .5));
    assert(near(picker_raw(0, 1, .28, false), 1) && near(picker_raw(0, 1, 9, false), 1));
    assert(near(picker_raw(.5, 0, .14, false), .25));  // reversed mid-travel, from .5
    assert(near(picker_raw(0, 1, 0, true), 1) && near(picker_raw(1, 0, .01, true), 0));
    assert(near(picker_on(0, 0), 1) && near(picker_on(0, 1), 0) && near(picker_on(1, 1), 1));
    assert(near(picker_light(1, false), 1.00) && near(picker_light(0, false), .42));
    assert(near(picker_light(1, true), .52) && near(picker_light(0, true), .30));
    // The game's own painting: fills its side whatever its shape and however far the seam is, never zoomed by it, its
    // ragged edge outside; the logo inside its side, above the status line or under the rail.
    assert(near(picker_light(1, false, true), 1.00) && near(picker_light(0, false, true), .66));
    for (const double W : {1280.0, 1680.0, 1920.0})
        for (const double focus : {0.0, .33, .5, 1.0})
            for (int step = 0; step <= 10; step++)
                for (int side = 0; side < 2; side++) {
                    const double raw = step / 10.0, ox = picker_offset(W);
                    const double top = picker_seam_x(raw, kPickerRailH) + ox, foot = picker_seam_x(raw, kDesignH) + ox;
                    const double x0 = side ? std::min(top, foot) : 0, x1 = side ? W : std::max(top, foot);
                    const double widest = kPickerChosen + ox + (kDesignH / 2 - kPickerRailH) * kPickerSlant;
                    const RectD r = art_rect(1024, 768, x0, x1, kPickerRailH, kDesignH, widest + 12, focus, focus, 1);
                    const double ex = kArtEdge * r.w - 1e-6, ey = kArtEdge * r.h - 1e-6;
                    assert(r.x + ex <= x0 && r.x + r.w - ex >= x1 && r.y + ey <= kPickerRailH && r.y + r.h - ey >= kDesignH);
                    assert(near(r.w / r.h, 1024.0 / 768) && near(r.w, art_rect(1024, 768, x0, x1, kPickerRailH, kDesignH, widest + 12, .5, .5, 1).w));
                    const double mid = picker_seam_mid(raw) + ox, side_w = side ? W - mid : mid;
                    const RectD l = art_logo(476, 242, side ? (mid + W) / 2 : mid / 2, side_w, picker_on(raw, side), false, false);
                    assert(l.x >= (side ? mid : 0) + 40 && l.x + l.w <= (side ? W : mid) - 40 && near(l.y + l.h, 566));
                }
    assert(art_logo(476, 242, 400, 770, 1, true, false).y > kPickerRailH && art_logo(476, 242, 400, 770, 1, true, true).y > 116);
    // One action set: no disabled resume on Home, no resume without a ROM.
    assert(home_actions(true, true).resume && !home_actions(true, false).resume);
    assert(!home_actions(false, true).resume && home_actions(false, false).play);
    assert(home_actions(false, false).details && home_actions(true, true).details);
    // The main button says so when it updates the game first; without a ROM there is nothing to update.
    assert(std::string(play_label(true, false)) == "Play" && std::string(play_label(true, true)) == "Update & Play");
    assert(std::string(play_label(false, false)) == "Choose ROM" && std::string(play_label(false, true)) == "Choose ROM");
    // Chrome: the seam crosses nothing. The rail is one group above the
    // scenes, and the actions sit in the chosen panel at their own y, in
    // both selections, mid-travel, and on a wider canvas.
    for (double W : {1280.0, 1600.0, 1920.0}) {
        for (bool music : {false, true}) {
            const PickerRail rail = picker_rail(W, music);
            assert(rail.options.y >= 0 && rail.options.y + rail.options.h <= kPickerRailH);
            assert(rail.options.x + rail.options.w <= rail.settings.x && rail.settings.x + rail.settings.w <= rail.about.x);
            assert(rail.about.x + rail.about.w <= (music ? rail.music.x : rail.quit.x));
            if (music) assert(rail.music.x + rail.music.w <= rail.quit.x);
            assert(near(rail.quit.x + rail.quit.w, W - 20) && rail.options.x > W / 2 - 200);
        }
        for (int game : {0, 1})
            for (double raw : {0.0, .25, .5, .75, 1.0})
                for (bool resume : {false, true}) {
                    const PickerActions a = picker_actions(game, raw, resume, W);
                    const SpanD safe = picker_safe(game, raw, 636, 688, W);
                    assert(a.play.x >= safe.x0 - 1e-9 && a.details.x + a.details.w <= safe.x1 + 1e-9);
                    assert(a.play.y == 636 && a.details.y == 636);
                    if (resume) assert(a.play.x + a.play.w <= a.resume.x && a.resume.x + a.resume.w <= a.details.x);
                    // Clear of the actual seam at the top and foot of the buttons.
                    for (double y : {636.0, 688.0}) {
                        const double seam = picker_seam_x(raw, y) + picker_offset(W);
                        assert(game == 0 ? a.details.x + a.details.w < seam : a.play.x > seam);
                    }
                    const SpanD line = picker_safe(game, raw, 604, 628, W);
                    assert(line.w() > 300 && line.x0 >= 24 && line.x1 <= W - 24);
                }
    }
    // Settled, the group is under its own game, not the window centre.
    assert(picker_actions(0, 0, true, 1280).details.x + picker_actions(0, 0, true, 1280).details.w < 700);
    assert(picker_actions(1, 1, true, 1280).play.x > 580);
    // Wider windows fill the sides; 16:9 and taller keep the design.
    assert(near(picker_canvas_w(1920, 1080), 1280) && near(picker_canvas_w(1280, 800), 1280));
    assert(near(picker_canvas_w(1920, 1000), 1382.4) && near(picker_canvas_w(3440, 1000), 1920));
    assert(near(picker_canvas_w(0, 0), 1280) && near(picker_offset(1600), 160));
    // Launcher options: both games, then this game, then updates.
    assert(launcher_section_row(11, 0) == 0 && launcher_section_row(11, 1) == 6 && launcher_section_row(11, 2) == 9);
    assert(launcher_section_row(10, 1) == 5 && launcher_section_row(10, 2) == 8);  // no layout row
    {   // One press, one action: a PlayStation controller seen twice (the reported remap chaos)
        PadEcho e;
        assert(e.accept(0, 7, 1000));    // Cross on the real pad: starts listening
        assert(!e.accept(0, 9, 1001));   // ...its virtual copy, a moment later: an echo, not the binding
        assert(e.accept(3, 7, 1400));    // the button the player meant: bound
        assert(!e.accept(3, 9, 1403));   // ...and its echo is not navigation
        assert(e.accept(3, 7, 1450));    // the same pad again is a real press (a double tap)
        assert(e.accept(3, 9, 1700));    // another pad, later: a real press
        assert(e.accept(1, 9, 1705));    // another button at once: a real press
        PadEcho f;
        assert(f.accept(0, 1, 0) && f.accept(0, 2, PadEcho::kEchoMs));  // the window's edge: a press
    }
    std::printf("launcher ux ok\n");
}
