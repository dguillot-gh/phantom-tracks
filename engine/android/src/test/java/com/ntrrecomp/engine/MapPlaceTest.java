package com.ntrrecomp.engine;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

/** The minimap's default place, with DsPad's own numbers on a 2280x1080 phone (a Galaxy S10+) at 4:3. */
public class MapPlaceTest {
    private static final float H = 1080, M = 16.2f, BAR = 420;
    private static final float[] DPAD = {63, 507, 390, 832};
    private static final float[] MENU = {16, 36, 116, 136}, MAP_BUTTON = {16, 155, 116, 255};
    private static final float[] SELECT = {181, 949, 271, 1039}, L = {40, 259, 300, 389};
    private static final float MAP = 215;

    private static List<float[]> of(float[]... boxes) {
        final List<float[]> l = new ArrayList<>();
        for (float[] b : boxes) l.add(b);
        return l;
    }

    private static float[] place(float bar, float[]... boxes) {
        return MapPlace.place(H, MAP, M, bar, of(boxes), DPAD, null);
    }

    @Test
    public void cornerWhenFree() {
        assertArrayEquals(new float[] {M, H - M - MAP, M + MAP * 4 / 3, H - M}, place(BAR, MENU, MAP_BUTTON), 0.1f);
    }

    @Test
    public void offTheTrainsButtonInTheCorner() {  // (the phone's own buttons are away on the train)
        final float ds = H / 192f;
        final float[] route = MapPlace.trainButton(false, 0, H, ds);
        final float[] r = MapPlace.place(H, MAP, M, 0, of(MENU), null, route);
        assertEquals("just above Route", route[1] - M, r[3], 0.1f);
        assertEquals(M, r[0], 0.1f);
        final float[] menu = MapPlace.trainButton(true, 0, H, ds);
        final float[] l = MapPlace.place(H, MAP, M, 0, of(MENU, menu), null, null);
        assertEquals("left-handed: beside Menu, not over the lever", menu[2] + M, l[0], 0.1f);
        assertEquals(H - M, l[3], 0.1f);
        assertTrue("clear of the rail switch", l[2] < 2280 / 2f - 44 * ds);
        assertEquals("a bar as wide as the map: its corner", H - M,
                MapPlace.place(H, MAP, M, BAR, of(MENU), null, MapPlace.trainButton(false, BAR, H, ds))[3], 0.1f);
    }

    @Test
    public void overTheDpadWhenSelectHasTheCorner() {
        final float[] r = place(BAR, MENU, MAP_BUTTON, SELECT);
        assertEquals(DPAD[1] - M, r[3], 0.1f);
        assertTrue("clear of the MAP button", r[1] >= MAP_BUTTON[3]);
        assertTrue("off the picture", r[2] <= BAR);
    }

    @Test
    public void justAboveSelectWithoutADpad() {
        final float[] r = MapPlace.place(H, MAP, M, BAR, of(MENU, MAP_BUTTON, SELECT), null, null);
        assertEquals(SELECT[1] - M, r[3], 0.1f);
    }

    @Test
    public void rightOfSelectWhenNothingElseFits() {
        assertEquals("L is over the D-pad", SELECT[2] + M, place(BAR, MENU, MAP_BUTTON, L, SELECT)[0], 0.1f);
        assertEquals("no bar, and L", SELECT[2] + M, place(0, MENU, MAP_BUTTON, L, SELECT)[0], 0.1f);
        assertEquals("no bar, no D-pad", SELECT[2] + M,
                MapPlace.place(H, MAP, M, 0, of(MENU, MAP_BUTTON, SELECT), null, null)[0], 0.1f);
    }

    @Test
    public void overTheDpadWithoutABar() {
        for (float bar : new float[] {0, 200}) {  // 21:9; a bar too narrow to shrink into
            final float[] r = place(bar, MENU, MAP_BUTTON, SELECT);
            assertArrayEquals(new float[] {M, DPAD[1] - M - MAP, M + MAP * 4 / 3, DPAD[1] - M}, r, 0.1f);
            assertTrue("clear of the MAP button", r[1] >= MAP_BUTTON[3]);
            assertArrayEquals("SELECT off: the same, not on the game's Menu", r, place(bar, MENU, MAP_BUTTON), 0.1f);
        }
    }

    @Test
    public void shrinksIntoANarrowBar() {
        final float[] r = place(238, MENU, MAP_BUTTON, SELECT);
        assertEquals("to the picture's edge", 238, r[2], 0.1f);
        assertEquals("4:3", (r[2] - r[0]) * 3 / 4, r[3] - r[1], 0.1f);
        assertTrue(r[3] - r[1] >= MAP * MapPlace.MIN_SHRINK);
    }

    // Phantom Hourglass's Menu button, in the corner of a picture that starts at `bar`.
    private static float[] game(float bar) { return new float[] {bar, 922, bar + 315, H}; }

    private static void clear(float[] r, float[]... boxes) {
        for (float[] b : boxes)
            assertTrue("clear of " + java.util.Arrays.toString(b),
                    r[0] >= b[2] || r[2] <= b[0] || r[1] >= b[3] || r[3] <= b[1]);
    }

    @Test
    public void aboveTheGamesMenuWithAController() {  // (the touch controls hidden, only the menu button stays)
        for (float bar : new float[] {0, 150}) {
            final float[] r = MapPlace.place(H, MAP, M, bar, of(MENU), null, game(bar));
            assertArrayEquals(new float[] {M, 922 - M - MAP, M + MAP * 4 / 3, 922 - M}, r, 0.1f);
        }
        final float[] wide = MapPlace.place(H, MAP, M, BAR, of(MENU), null, game(BAR));
        assertEquals("a wide bar: still the corner", H - M, wide[3], 0.1f);
        final float[] narrow = MapPlace.place(H, MAP, M, 238, of(MENU), null, game(238));
        assertEquals("a narrow bar: smaller, in it", 238, narrow[2], 0.1f);
        assertEquals("...in the corner", H - M, narrow[3], 0.1f);
    }

    @Test
    public void offTheGamesMenuWithL() {
        for (float bar : new float[] {0, 150, 238, BAR}) {
            final float[] r = MapPlace.place(H, MAP, M, bar, of(MENU, MAP_BUTTON, L, SELECT), DPAD, game(bar));
            clear(r, MENU, MAP_BUTTON, L, SELECT, DPAD, game(bar));
            assertEquals("its size", MAP, r[3] - r[1], 0.1f);
        }
    }

    @Test
    public void theGamesMenuChangesNothingWhereItWasClear() {
        for (float bar : new float[] {0, 200, 238, BAR}) {
            final float[] r = MapPlace.place(H, MAP, M, bar, of(MENU, MAP_BUTTON, SELECT), DPAD, game(bar));
            assertArrayEquals(place(bar, MENU, MAP_BUTTON, SELECT), r, 0.1f);
        }
    }

    @Test
    public void keepsItsSizeWhereItFits() {
        for (float[] r : new float[][] {place(BAR), place(BAR, SELECT), place(BAR, L, SELECT)}) {
            assertEquals(MAP, r[3] - r[1], 0.1f);
            assertEquals(MAP * 4 / 3, r[2] - r[0], 0.1f);
        }
    }
}
