package com.ntrrecomp.engine;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

/** The on-screen buttons over the ship's lever, Route and Menu, with DsPad's own places on a 2280x1080 phone. */
public class ShipButtonsTest {
    private static final float W = 2280, H = 1080, FACE = 0.065f, SMALL = 0.045f;

    private static boolean covers(float across, boolean fromRight, float x, float y, float r) {
        return covers(across, fromRight, x, y, r, false);
    }

    private static boolean covers(float across, boolean fromRight, float x, float y, float r, boolean leverLeft) {
        final float scale = Math.min(W / across, H / 192), width = across * scale;
        return ShipButtons.covers(fromRight ? W - x * H : x * H, y * H, r * H * 1.2f, (W - width) / 2,
                (H - 192 * scale) / 2, width, scale, leverLeft);
    }

    private static void all(boolean want, float across) {
        assertEquals("X", want, covers(across, true, 0.24f, 0.48f, FACE));
        assertEquals("Start", want, covers(across, true, 0.24f, 0.92f, SMALL));
        assertEquals("Select", want, covers(across, false, 0.24f, 0.92f, SMALL));
    }

    @Test
    public void besideThePictureNothingIsCovered() {
        all(false, 256);
        assertEquals("A", false, covers(256, true, 0.10f, 0.62f, FACE));
        assertEquals("B", false, covers(256, true, 0.24f, 0.76f, FACE));
    }

    @Test
    public void aWidePictureIsCovered() {
        for (float across : new float[] {308, 342, 448}) all(true, across);  // 16:10, 16:9, 21:9
        assertEquals("A on Stop, 21:9", true, covers(448, true, 0.10f, 0.62f, FACE));
    }

    @Test
    public void theOpenSeaIsNot() {
        assertEquals(false, ShipButtons.covers(W / 2, H / 2, 80, 0, 51, W, 5.09f, false));
    }

    /** The game's Left-handed: the lever under A B X Y only when those are on the left too (the app's Left-handed). */
    @Test
    public void theLeverAtTheLeft() {
        for (float across : new float[] {308, 342, 448}) {
            assertEquals("X at the right", false, covers(across, true, 0.24f, 0.48f, FACE, true));
            assertEquals("X at the left", true, covers(across, false, 0.24f, 0.48f, FACE, true));
            assertEquals("X at the left, the lever at the right", false, covers(across, false, 0.24f, 0.48f, FACE, false));
            assertEquals("Start on Route", true, covers(across, true, 0.24f, 0.92f, SMALL, true));
            assertEquals("Select on Menu", true, covers(across, false, 0.24f, 0.92f, SMALL, true));
        }
    }

    /** Single fills the window, whichever wide shape is picked: Start and Select out in a 20:9 phone's bars at 16:9. */
    @Test
    public void singleFillsALongPhone() {
        final float w = 2712, h = 1220, y = 1123, r = 26 * 1.2f;
        for (float x : new float[] {2566, 146}) {
            assertEquals("beside a 16:9 picture", false, overShip(w, h, 342, x, y, r));
            assertEquals("Single", true, overShip(w, h, CornerTools.singleAcross(w, h), x, y, r));
        }
    }

    private static boolean overShip(float w, float h, float across, float x, float y, float reach) {
        final float scale = Math.min(w / across, h / 192), width = across * scale;
        for (boolean leverLeft : new boolean[] {false, true})
            if (!ShipButtons.covers(x, y, reach, (w - width) / 2, (h - 192 * scale) / 2, width, scale, leverLeft)) return false;
        return true;
    }
}
