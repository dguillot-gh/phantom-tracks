package com.ntrrecomp.engine;

import org.junit.Test;
import static org.junit.Assert.*;

public class LauncherUxTest {
    private static void near(double want, double got) { assertEquals(want, got, 0.001); }

    @Test public void introEveryOpen() {
        assertTrue(LauncherUx.shouldShowSplash(true, false, false, false));    // a fresh open
        assertTrue(LauncherUx.shouldShowSplash(true, false, false, false));    // and the next one
        assertFalse(LauncherUx.shouldShowSplash(false, false, false, false));  // rotation / restore / return
        assertTrue(LauncherUx.shouldShowSplash(false, false, false, true));    // Replay intro
        assertFalse(LauncherUx.shouldShowSplash(true, true, false, false));    // bench
        assertFalse(LauncherUx.shouldShowSplash(true, false, true, true));     // continue relaunch
    }

    @Test public void round2Beats() {
        near(3.00, LauncherUx.splashDuration(false));
        near(1.70, LauncherUx.splashDuration(true));
        // Entrance: rises and fades in, smaller, still inverted before the turn.
        LauncherUx.SplashState s = LauncherUx.splashState(0, false);
        near(0, s.markAlpha); near(.78, s.markScale); near(180, s.angleDeg);
        assertTrue(s.markOffsetY > 0);
        s = LauncherUx.splashState(.45, false);
        near(1, s.markAlpha);
        // The turn is cosine ease-in-out: halfway at the middle, gentle at both ends (the old
        // ease-out was most of the way round almost at once).
        near(90, LauncherUx.splashState(.73, false).angleDeg);
        assertTrue(LauncherUx.splashState(.50, false).angleDeg > 150);
        assertTrue(LauncherUx.splashState(.96, false).angleDeg < 30);
        assertTrue(LauncherUx.splashState(.73, false).markOffsetY < 0);        // the lift
        assertTrue(LauncherUx.splashState(.73, false).markScale > 1);          // the swell
        // Upright at 1.08, a small overshoot past it, settled by 1.38.
        near(0, LauncherUx.splashState(1.08, false).angleDeg);
        assertTrue(LauncherUx.splashState(1.23, false).angleDeg < 0);
        near(0, LauncherUx.splashState(1.38, false).angleDeg);
        // Sand settles 1.02-1.28 with the bloom; rails on their own clock; title after them.
        near(0, LauncherUx.splashState(1.02, false).settle);
        near(1, LauncherUx.splashState(1.28, false).settle);
        assertTrue(LauncherUx.splashState(1.30, false).bloom > .3);
        near(0, LauncherUx.splashState(.95, false).railsP);
        near(1, LauncherUx.splashState(1.45, false).railsP);
        near(0, LauncherUx.splashState(1.18, false).titleAlpha);
        near(1, LauncherUx.splashState(1.48, false).titleAlpha);
        assertTrue(LauncherUx.splashState(1.18, false).titleRise > 0);
        // Longer dwell: still fully settled at 2.70, then crossfade, everything gone at 3.00.
        near(1, LauncherUx.splashState(2.70, false).midnightAlpha);
        near(1, LauncherUx.splashState(2.70, false).titleAlpha);
        s = LauncherUx.splashState(3.00, false);
        near(0, s.midnightAlpha); near(0, s.markAlpha); near(0, s.titleAlpha); near(0, s.railsAlpha);
        assertTrue(LauncherUx.splashState(2.85, false).midnightAlpha > .2);
        assertTrue(LauncherUx.splashState(2.85, false).midnightAlpha < .8);
    }

    @Test public void reducedMotionIsSettledFade() {
        LauncherUx.SplashState s = LauncherUx.splashState(.60, true);
        near(0, s.angleDeg); near(1, s.settle); near(1, s.railsP); near(0, s.bloom);
        near(1, s.markAlpha); near(1, s.titleAlpha); near(0, s.markOffsetY);
        near(0, LauncherUx.splashState(0, true).markAlpha);
        near(1, LauncherUx.splashState(.30, true).markAlpha);
        near(0, LauncherUx.splashState(1.70, true).midnightAlpha);
        near(0, LauncherUx.splashState(1.70, true).markAlpha);
    }

    @Test public void skipNeedsAFreshPressAfterRelease() {
        LauncherUx.SkipGate g = new LauncherUx.SkipGate();
        assertFalse(g.press(.10, true));          // held from launch: no release seen yet
        g.noteReleased();
        assertFalse(g.press(.20, false));         // a repeat is not a fresh press
        assertTrue(g.press(.90, true));
        assertFalse(g.press(1.0, true));          // one skip only
        near(.90, g.shownT(1.0));                 // the composition freezes, then fades
        near(1.05, g.end(3.00));
        near(1, g.alpha(.90));
        assertTrue(g.alpha(.975) > .2 && g.alpha(.975) < .8);
        near(0, g.alpha(1.05));
        LauncherUx.SkipGate late = new LauncherUx.SkipGate();
        late.noteReleased();
        assertTrue(late.press(2.94, true));
        near(3.00, late.end(3.00));               // a late skip never extends the intro
    }

    @Test public void launchJingleGateAndCap() {
        assertFalse(LauncherUx.launchJingleWanted(0, 0, true, false));   // sounds off: no delay
        assertTrue(LauncherUx.launchJingleWanted(1, 0, true, false));
        assertTrue(LauncherUx.launchJingleWanted(2, 0, true, false));    // legacy sounds=2 is on
        assertTrue(LauncherUx.launchJingleWanted(1, LauncherUx.LAUNCH_GEM, true, false));
        assertFalse(LauncherUx.launchJingleWanted(1, LauncherUx.LAUNCH_OFF, true, false));
        assertFalse(LauncherUx.launchJingleWanted(2, LauncherUx.LAUNCH_OFF, true, false));
        assertTrue(LauncherUx.launchJingleWanted(1, 99, true, false));   // unknown: the puzzle
        assertFalse(LauncherUx.launchJingleWanted(1, 0, false, false));  // no ROM: silence
        assertFalse(LauncherUx.launchJingleWanted(1, 0, true, true));    // bench / relaunch
        assertEquals(LauncherUx.LAUNCH_PUZZLE, LauncherUx.clampLaunchSound(-1));
        assertEquals(LauncherUx.LAUNCH_PUZZLE, LauncherUx.clampLaunchSound(99));
        assertEquals(LauncherUx.LAUNCH_OFF, LauncherUx.clampLaunchSound(LauncherUx.LAUNCH_OFF));
        assertEquals(1308, LauncherUx.launchJingleMs(32000 * 2 * 1308 / 1000, 32000, 2));
        assertEquals(3300, LauncherUx.launchJingleMs(32000 * 2 * 3300 / 1000, 32000, 2)); // the gem, whole
        assertEquals(4500, LauncherUx.launchJingleMs(32000 * 2 * 10, 32000, 2)); // capped
        assertEquals(0, LauncherUx.launchJingleMs(0, 32000, 2));
        // The launch waits a head start, never the sound: the puzzle and the gem both
        // launch after the same short moment and ring out over the game. A sound shorter
        // than the head start is not padded, and nothing unusable waits at all.
        assertEquals(200, LauncherUx.launchHeadStartMs(1308));
        assertEquals(200, LauncherUx.launchHeadStartMs(3300));
        assertEquals(200, LauncherUx.launchHeadStartMs(4500));
        assertEquals(120, LauncherUx.launchHeadStartMs(120));
        assertEquals(0, LauncherUx.launchHeadStartMs(0));
        assertEquals(0, LauncherUx.launchHeadStartMs(-1));
    }

    @Test public void launchSoundRowMigration() {
        // Callers read a missing sounds key as 0 and a missing choice as the puzzle, so a
        // fresh install (0, puzzle) is Off, and sounds off is Off whatever choice is stored.
        assertEquals(LauncherUx.LAUNCH_OFF,
                LauncherUx.launchRowChoice(0, LauncherUx.LAUNCH_PUZZLE));
        for (int choice = 0; choice <= LauncherUx.LAUNCH_OFF; choice++)
            assertEquals(LauncherUx.LAUNCH_OFF, LauncherUx.launchRowChoice(0, choice));
        assertEquals(LauncherUx.LAUNCH_PUZZLE,
                LauncherUx.launchRowChoice(1, LauncherUx.LAUNCH_PUZZLE));
        // The legacy fairy test (sounds=2) is simply on: no stored choice stays the puzzle,
        // and a stored sound is kept under either on value.
        assertEquals(LauncherUx.LAUNCH_PUZZLE,
                LauncherUx.launchRowChoice(2, LauncherUx.LAUNCH_PUZZLE));
        for (int choice = LauncherUx.LAUNCH_ITEM; choice <= LauncherUx.LAUNCH_GEM; choice++) {
            assertEquals(choice, LauncherUx.launchRowChoice(1, choice));
            assertEquals(choice, LauncherUx.launchRowChoice(2, choice));
        }
        assertEquals(LauncherUx.LAUNCH_OFF, LauncherUx.launchRowChoice(1, LauncherUx.LAUNCH_OFF));
        assertEquals(LauncherUx.LAUNCH_OFF, LauncherUx.launchRowChoice(2, LauncherUx.LAUNCH_OFF));
        // Unknown values: a choice nobody offered is the puzzle, sounds below 0 is off and
        // above 2 clamps to legacy on.
        assertEquals(LauncherUx.LAUNCH_PUZZLE, LauncherUx.launchRowChoice(1, -1));
        assertEquals(LauncherUx.LAUNCH_PUZZLE, LauncherUx.launchRowChoice(2, 99));
        assertEquals(LauncherUx.LAUNCH_OFF, LauncherUx.launchRowChoice(-1, LauncherUx.LAUNCH_GEM));
        assertEquals(LauncherUx.LAUNCH_GEM, LauncherUx.launchRowChoice(7, LauncherUx.LAUNCH_GEM));
        // The launch gate follows the row.
        assertFalse(LauncherUx.launchJingleWanted(0, LauncherUx.LAUNCH_GEM, true, false));
        assertTrue(LauncherUx.launchJingleWanted(2, LauncherUx.LAUNCH_PUZZLE, true, false));
    }

    @Test public void layoutGate() {
        assertTrue(LauncherUx.focusLayout(LauncherUx.DEFAULT_LAYOUT, true, 2));
        assertTrue(LauncherUx.focusLayout(1, true, 2));
        assertFalse(LauncherUx.focusLayout(0, true, 2));
        assertFalse(LauncherUx.focusLayout(1, false, 1));
        assertEquals(0, LauncherUx.clampLayout(9));
    }

    @Test public void continuePictureNeedsOptInStateAndFreshPair() {
        final long t = 1_700_000_000_000L;
        assertTrue(LauncherUx.pictureTimely(true, true, t, t + 1000));
        assertFalse(LauncherUx.pictureTimely(false, true, t, t));            // default off
        assertFalse(LauncherUx.pictureTimely(true, false, t, t));            // no resume state
        assertFalse(LauncherUx.pictureTimely(true, true, t, t + 11 * 60_000L)); // stale
        assertFalse(LauncherUx.pictureTimely(true, true, 0, t));
    }

    @Test public void newestTimelyPictureWinsTieToBottom() {
        final long t = 1_700_000_000_000L;
        assertEquals(1, LauncherUx.chooseContinuePicture(t, t, t));              // tie: bottom
        assertEquals(2, LauncherUx.chooseContinuePicture(t, t - 5000, t));       // fresh resume.png
        assertEquals(1, LauncherUx.chooseContinuePicture(t, t, t - 5000));
        assertEquals(2, LauncherUx.chooseContinuePicture(t, t - 11 * 60_000L, t)); // stale bottom ignored
        assertEquals(0, LauncherUx.chooseContinuePicture(t, 0, 0));
        assertEquals(0, LauncherUx.chooseContinuePicture(0, t, t));              // no state
        assertEquals(0, LauncherUx.chooseContinuePicture(t, t - 11 * 60_000L, t + 11 * 60_000L));
    }

    @Test public void pictureCacheKeyedByStampNotPath() {
        final String a = LauncherUx.fileStamp("states/resume.png", 1000, 5000);
        assertEquals(a, LauncherUx.fileStamp("states/resume.png", 1000, 5000));
        assertNotEquals(a, LauncherUx.fileStamp("states/resume.png", 2000, 5000)); // rewritten, same size
        assertNotEquals(a, LauncherUx.fileStamp("states/resume.png", 1000, 6000)); // new size
        assertNotEquals(a, LauncherUx.fileStamp("states/resume.png", 0, 0));       // gone
        assertNotEquals(a, LauncherUx.fileStamp("states/resume_bottom.png", 1000, 5000));
    }

    @Test public void bottomScreenCropAndContain() {
        assertEquals(192, LauncherUx.bottomTop(256, 384, false));
        assertEquals(0, LauncherUx.bottomTop(256, 192, false));
        assertEquals(0, LauncherUx.bottomTop(1024, 768, true));
        assertEquals(0, LauncherUx.bottomTop(0, 0, false));
        assertArrayEquals(new int[] {1000, 720}, LauncherUx.contain(1000, 720, 1000, 900));
        assertArrayEquals(new int[] {500, 360}, LauncherUx.contain(1000, 720, 900, 360));
        assertArrayEquals(new int[] {320, 240}, LauncherUx.contain(256, 192, 320, 400)); // 4:3 whole
    }

    @Test public void blankAndCorruptPicturesRefused() {
        assertTrue(LauncherUx.blankish(null));
        assertTrue(LauncherUx.blankish(new int[0]));
        assertTrue(LauncherUx.blankish(new int[] {0xFF000000, 0xFF050505, 0xFF020202}));
        assertFalse(LauncherUx.blankish(new int[] {0xFF000000, 0xFFFFFFFF, 0xFF2288CC}));
    }

    @Test public void musicVolumeLabelsAndStepping() {
        near(0, LauncherUx.volumeGain(0));
        near(.64, LauncherUx.volumeGain(8));
        near(1, LauncherUx.volumeGain(10));
        near(1, LauncherUx.volumeGain(99));
        near(0, LauncherUx.volumeGain(-3));
        assertEquals("Off", LauncherUx.musicLabel(-1, 20));
        assertEquals("Title theme", LauncherUx.musicLabel(0, 20));
        assertEquals("Track 2 of 20", LauncherUx.musicLabel(1, 20));
        assertEquals("Track 20 of 20", LauncherUx.musicLabel(19, 20));
        assertEquals(0, LauncherUx.stepMusicIndex(-1, 20, 1));
        assertEquals(-1, LauncherUx.stepMusicIndex(0, 20, -1));
        assertEquals(-1, LauncherUx.stepMusicIndex(19, 20, 1));   // wraps through Off
        assertEquals(19, LauncherUx.stepMusicIndex(-1, 20, -1));
        assertEquals(-1, LauncherUx.stepMusicIndex(0, 0, 1));
        assertEquals(0, LauncherUx.clampSounds(-1));
        assertEquals(2, LauncherUx.clampSounds(7));
    }

    @Test public void musicKeyGenerationLoopAndFades() {
        final String k = LauncherUx.musicWantKey("ph", 0, "/rom.nds", 1000, 5000);
        assertEquals(k, LauncherUx.musicWantKey("ph", 0, "/rom.nds", 1000, 5000)); // same want: no-op
        assertNotEquals(k, LauncherUx.musicWantKey("st", 0, "/rom.nds", 1000, 5000));
        assertNotEquals(k, LauncherUx.musicWantKey("ph", 1, "/rom.nds", 1000, 5000));
        assertNotEquals(k, LauncherUx.musicWantKey("ph", -1, "/rom.nds", 1000, 5000));
        assertNotEquals(k, LauncherUx.musicWantKey("ph", 0, "/rom.nds", 2000, 5000)); // ROM replaced
        LauncherUx.Generation g = new LauncherUx.Generation();
        final long first = g.begin();
        assertTrue(g.accept(first));
        final long second = g.invalidate();       // a launch, or a retarget
        assertFalse(g.accept(first));             // the late render is dropped
        assertTrue(g.accept(second));
        assertEquals(500, LauncherUx.loopFrame(500, 1000, 200));
        assertEquals(200, LauncherUx.loopFrame(1000, 1000, 200));  // the real loop start
        assertEquals(0, LauncherUx.loopFrame(1000, 1000, 0));
        assertEquals(0, LauncherUx.loopFrame(1000, 1000, 5000));   // outside the track
        assertEquals(0, LauncherUx.loopFrame(10, 0, 0));
        near(.5, LauncherUx.fadeStep(0, 1, 9600, 32000));          // half of the 0.60 s fade in
        near(1, LauncherUx.fadeStep(0, 1, 32000, 32000));
        near(.5, LauncherUx.fadeStep(1, 0, 4000, 32000));          // half of the 0.25 s fade out
        near(0, LauncherUx.fadeStep(1, 0, 32000, 32000));
    }

    @Test public void pickerGeometry() {
        // Exact picker split in landscape, mirrored; equal only mid-animation.
        near(770.0 / 1280, LauncherUx.pickerSeamFraction(0, true));
        near(510.0 / 1280, LauncherUx.pickerSeamFraction(1, true));
        near(.5, LauncherUx.pickerSeamFraction(.5, true));
        // Portrait: chosen game dominant, other a tappable sliver, never pinched shut.
        near(.74, LauncherUx.pickerSeamFraction(0, false));
        near(.26, LauncherUx.pickerSeamFraction(1, false));
        assertTrue(LauncherUx.pickerSeamAt(0, false, 1, .46) < .86);
        assertTrue(LauncherUx.pickerSeamAt(1, false, 0, .46) > .14);
        // Slant leans right at the top, left at the bottom, exact at mid height.
        assertTrue(LauncherUx.pickerSeamAt(0, true, 0, 1280.0 / 720) > 770.0 / 1280);
        assertTrue(LauncherUx.pickerSeamAt(0, true, 1, 1280.0 / 720) < 770.0 / 1280);
        near(770.0 / 1280, LauncherUx.pickerSeamAt(0, true, .5, 1280.0 / 720));
        // 0.28 s linear side, smoothstep at draw; reduced motion lands at once.
        near(0, LauncherUx.pickerRaw(0, 1, 0, false));
        near(.5, LauncherUx.pickerRaw(0, 1, 140, false));
        near(1, LauncherUx.pickerRaw(0, 1, 280, false));
        near(1, LauncherUx.pickerRaw(0, 1, 1, true));
        assertTrue(LauncherUx.pickerSeamFraction(.25, true) > .56);  // eased, not linear
        near(1, LauncherUx.pickerOn(0, 0)); near(0, LauncherUx.pickerOn(0, 1));
        assertEquals(0, LauncherUx.pickerHit(.2, .6));
        assertEquals(1, LauncherUx.pickerHit(.8, .6));
        near(1, LauncherUx.pickerLight(1, false)); near(.42, LauncherUx.pickerLight(0, false));
        near(.52, LauncherUx.pickerLight(1, true)); near(.30, LauncherUx.pickerLight(0, true));
        near(1, LauncherUx.pickerLight(1, false, true)); near(.66, LauncherUx.pickerLight(0, false, true));
    }

    @Test public void romPaintings() {
        // Every painting's place fills its side, wherever the seam is, on any phone; and the seam never zooms it.
        final double[][] places = {{.47, .40, 1}, {.50, .40, 1}, {.33, .42, 1.12},
                {.52, .50, 1}, {.56, .60, 1}, {.40, .04, 1}, {.64, .15, 1}, {.68, .04, 1}};
        final double[][] stages = {{2400, 830}, {3040, 1120}, {1280, 860}, {1000, 900}};
        for (double[] p : places) for (double[] s : stages) for (int side = 0; side < 2; side++) {
            final double w = s[0], h = s[1], widest = LauncherUx.pickerSeamAt(0, true, 0, w / h) * w;
            double before = 0;
            for (double raw = 0; raw <= 1.001; raw += .1) {
                final double a = LauncherUx.pickerSeamAt(raw, true, 0, w / h) * w, b = LauncherUx.pickerSeamAt(raw, true, 1, w / h) * w;
                final double x0 = side == 0 ? 0 : Math.min(a, b), x1 = side == 0 ? Math.max(a, b) : w;
                final double[] r = LauncherUx.artRect(1024, 768, x0, x1, 0, h, widest, p[0], p[1], p[2]);
                final double ex = LauncherUx.ART_EDGE * r[2], ey = LauncherUx.ART_EDGE * r[3];
                assertTrue(r[0] + ex <= x0 + .01 && r[0] + r[2] - ex >= x1 - .01);
                assertTrue(r[1] + ey <= .01 && r[1] + r[3] - ey >= h - .01);
                near(1024 / 768.0, r[2] / r[3]);
                if (raw > 0) near(before, r[2]);
                before = r[2];
            }
        }
        // The logo stays in its room, at the foot or at the top.
        double[] l = LauncherUx.artLogo(400, 200, 500, 300, 200, false, 14, 800);
        near(300, l[2]); near(150, l[3]); near(350, l[0]); near(650, l[1]);
        l = LauncherUx.artLogo(400, 200, 500, 900, 200, true, 14, 800);
        near(400, l[2]); near(14, l[1]);
        // At the top it keeps clear of the buttons: as it is, moved, or smaller (and still in its shape).
        assertArrayEquals(l, LauncherUx.artLogoBetween(l, 200, 800), .001);
        assertArrayEquals(new double[] {250, 14, 400, 200}, LauncherUx.artLogoBetween(l, 200, 650), .001);
        assertArrayEquals(new double[] {400, 14, 200, 100}, LauncherUx.artLogoBetween(l, 400, 600), .001);
        assertArrayEquals(new double[] {700, 14, 0, 0}, LauncherUx.artLogoBetween(l, 700, 600), .001);
        near(0, LauncherUx.artFade(1000, 1000, false)); near(1, LauncherUx.artFade(1000, 1450, false));
        near(1, LauncherUx.artFade(0, 5, false)); near(1, LauncherUx.artFade(1000, 1000, true));
    }

    @Test public void gameStatus() {
        // No ROM wins over everything, whatever is lying around.
        assertEquals(LauncherUx.STATUS_ROM_REQUIRED, LauncherUx.gameStatus(false, false, false));
        assertEquals(LauncherUx.STATUS_ROM_REQUIRED, LauncherUx.gameStatus(false, true, true));
        // A ROM with no built game needs a build; stale cannot apply to a module that is not there.
        assertEquals(LauncherUx.STATUS_NEEDS_BUILD, LauncherUx.gameStatus(true, false, false));
        assertEquals(LauncherUx.STATUS_NEEDS_BUILD, LauncherUx.gameStatus(true, false, true));
        // The bug: a game built by an older app install showed Ready, then selecting it
        // started the update. It needs an update, and only a current build is Ready.
        assertEquals(LauncherUx.STATUS_NEEDS_UPDATE, LauncherUx.gameStatus(true, true, true));
        assertEquals(LauncherUx.STATUS_READY, LauncherUx.gameStatus(true, true, false));
        assertEquals("Ready", LauncherUx.gameStatusLabel(LauncherUx.STATUS_READY));
        assertEquals("Needs update", LauncherUx.gameStatusLabel(LauncherUx.STATUS_NEEDS_UPDATE));
        assertEquals("Needs build", LauncherUx.gameStatusLabel(LauncherUx.STATUS_NEEDS_BUILD));
        assertEquals("ROM required", LauncherUx.gameStatusLabel(LauncherUx.STATUS_ROM_REQUIRED));
    }

    @Test public void canonicalKeys() {
        assertEquals("splash_fade", LauncherUx.KEY_SPLASH_FADE);
        assertEquals("continue_picture", LauncherUx.KEY_CONTINUE_PICTURE);
        assertEquals("continue_picture_ph", LauncherUx.continuePictureKey("ph"));
        assertEquals("continue_picture_st", LauncherUx.continuePictureKey("st"));
        assertEquals("music_ph", LauncherUx.musicKey("ph"));
        assertEquals("music_st", LauncherUx.musicKey("st"));
        assertEquals("volume", LauncherUx.KEY_VOLUME);
        assertEquals("launcher_sounds", LauncherUx.KEY_LAUNCHER_SOUNDS);
        assertEquals("launch_sound", LauncherUx.KEY_LAUNCH_SOUND);
        assertEquals(8, LauncherUx.DEFAULT_VOLUME);
    }
}
