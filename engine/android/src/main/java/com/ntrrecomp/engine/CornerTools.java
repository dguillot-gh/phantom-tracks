package com.ntrrecomp.engine;

/** Where MIC, LID and BLOW go by default (held sideways): in the bar beside the picture, in its top right corner. A
 *  picture too wide for that has the game's equipped item there (on the train the whistle), so the row goes to the left
 *  of it; at sea in the Single layout the minimap and its Map / Hide words are there, and it goes to the left of those.
 *  Without Android's classes: a unit test covers it. Pixels of the window, from its right edge; the game's places in the
 *  DS's pixels, from the picture's right edge. */
final class CornerTools {
    // The item with "Put Away" under it is 50 wide, the whistle's cord less. The minimap is 98, its words up to 30 more.
    private static final float ITEM = 54, SEA_MAP = 132;

    // The widest picture the Single layout draws: 32:9 (kOneViewMaxExtra in frontend/src/single_screen.hpp).
    private static final float SINGLE_MAX = 256 + 2 * 213;

    private CornerTools() {}

    /** The picture's width in the DS's pixels in the Single layout with Widescreen on, whichever shape is picked: it
     *  fills the window (single_wide_extra in frontend/src/single_screen.hpp). */
    static float singleAcross(float width, float height) {
        return Math.max(256, Math.min(SINGLE_MAX, 192 * width / height));
    }

    /**
     * How far the row moves in from the right.
     *
     * @param start  the row's right end, where it is in the corner
     * @param end    its left end
     * @param bottom its lower edge, from the window's top
     * @param bar    the bar's width beside the picture
     * @param top    the picture's top edge
     * @param scale  the window's pixels to one of the DS's
     * @param seaMap at sea with the minimap in that corner
     */
    static float shift(float start, float end, float bottom, float bar, float top, float scale, boolean seaMap) {
        if (end <= bar || bottom <= top) return 0;  // (beside the picture, or above it)
        return bar + (seaMap ? SEA_MAP : ITEM) * scale - start;
    }
}
