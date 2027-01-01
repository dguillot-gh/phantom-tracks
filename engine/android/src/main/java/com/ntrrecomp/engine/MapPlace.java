package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.List;

/** Where the corner minimap goes by default (DsPad.defaultMapRect), without Android's classes: a unit test covers it.
 *  Rectangles are {left, top, right, bottom} in pixels. */
final class MapPlace {
    static final float MIN_SHRINK = 2f / 3f;

    private MapPlace() {}

    /**
     * The bottom-left corner if no button is there. Otherwise the lowest free place in the bar beside the picture, just
     * above a control (over the D-pad, say), so the map stays off the game's own buttons: smaller if the bar is too
     * narrow for it, down to MIN_SHRINK. With hardly any bar (21:9) it is over the picture: above the D-pad first, as
     * the game's hearts and Menu button are in the corners. With no room anywhere (L switched on), right of the button
     * in the corner; but never on the game's own button in the picture's corner (gameButton): just above that.
     *
     * @param mapHeight the map's height (it is 4:3)
     * @param margin    the room kept around it
     * @param barWidth  the bar's width: the picture starts there
     * @param buttons   the controls on the left but the D-pad
     * @param dpad      the D-pad's (or stick's) box, or null: the corner may reach over its lower edge, no other place
     * @param gameButton the game's button in the picture's bottom-left corner (Phantom Hourglass's Menu,
     *                   the train's Route), or null
     */
    static float[] place(float screenHeight, float mapHeight, float margin, float barWidth, List<float[]> buttons,
                         float[] dpad, float[] gameButton) {
        final float w = mapHeight * 4f / 3f;
        final float fits = Math.min(1f, (barWidth - margin) / w);
        if (fits < MIN_SHRINK && dpad != null) {
            final float[] r = at(dpad[1] - margin, w, mapHeight, margin);
            if (r[1] >= margin && free(r, buttons)) return r;
        }

        final float[] corner = at(screenHeight - margin, w, mapHeight, margin);
        final boolean onGame = gameButton != null && overlap(corner, gameButton);
        if (!onGame && free(corner, buttons)) return corner;

        if (fits >= MIN_SHRINK) {
            if (onGame) {  // (the corner, in the bar)
                final float[] r = at(screenHeight - margin, w * fits, mapHeight * fits, margin);
                if (free(r, buttons)) return r;
            }
            float[] best = null;
            for (int i = 0; i <= buttons.size(); i++) {
                final float[] under = i < buttons.size() ? buttons.get(i) : dpad;
                if (under == null) continue;
                final float[] r = at(under[1] - margin, w * fits, mapHeight * fits, margin);
                if (r[1] < margin || !free(r, buttons) || (dpad != null && overlap(r, dpad))) continue;
                if (best == null || r[3] > best[3]) best = r;
            }
            if (best != null) return best;
        }

        rightOf(corner, buttons, margin);
        if (gameButton == null || !overlap(corner, gameButton)) return corner;
        final float[] above = at(gameButton[1] - margin, w, mapHeight, margin);
        final List<float[]> all = new ArrayList<>(buttons);
        if (dpad != null) all.add(dpad);
        rightOf(above, all, margin);
        return above;
    }

    /** The train's button in the picture's bottom-left corner (Spirit Tracks): Route, or Menu for a left-handed save.
     *  `ds`: how many pixels one of the DS's is. */
    static float[] trainButton(boolean leftHanded, float pictureLeft, float pictureBottom, float ds) {
        return new float[] {pictureLeft, pictureBottom - 29f * ds, pictureLeft + (leftHanded ? 58f : 38f) * ds, pictureBottom};
    }

    // Moved right until it is on none of them (each step passes one, so as many rounds as there are do).
    private static void rightOf(float[] r, List<float[]> boxes, float margin) {
        final float w = r[2] - r[0];
        for (int i = 0; i < boxes.size(); i++)
            for (float[] b : boxes) {
                if (!overlap(r, b)) continue;
                r[0] = b[2] + margin;
                r[2] = r[0] + w;
            }
    }

    private static float[] at(float bottom, float w, float h, float left) {
        return new float[] {left, bottom - h, left + w, bottom};
    }

    private static boolean free(float[] r, List<float[]> boxes) {
        for (float[] b : boxes) if (overlap(r, b)) return false;
        return true;
    }

    private static boolean overlap(float[] a, float[] b) {
        return a[0] < b[2] && a[2] > b[0] && a[1] < b[3] && a[3] > b[1];
    }
}
