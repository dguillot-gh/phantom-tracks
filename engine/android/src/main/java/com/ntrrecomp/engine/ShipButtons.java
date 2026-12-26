package com.ntrrecomp.engine;

/** At sea (Phantom Hourglass), which on-screen buttons would cover the game's own: the Go / Stop lever, Route and Menu
 *  are at the picture's edges, so a wide picture puts them under A B X Y, Start and Select. With the game's own Hand
 *  Setting on Left-handed the lever is at the left edge; Route and Menu stay. Without Android's classes:
 *  a unit test covers it. Pixels of the window; the game's places in the DS's pixels, from the picture's edges. */
final class ShipButtons {
    private static final float LEVER_W = 40, LEVER_TOP = 66, LEVER_BOTTOM = 137;
    private static final float ROUTE_W = 48, ROUTE_TOP = 168, MENU_W = 56, MENU_TOP = 164, HEIGHT = 192;

    private ShipButtons() {}

    /**
     * @param x      the button's centre
     * @param y      the button's centre
     * @param reach  how far from it a touch still counts
     * @param left   the picture's left edge
     * @param top    the picture's top edge
     * @param width  the picture's width
     * @param scale  the window's pixels to one of the DS's
     * @param leverLeft  the lever is at the left edge
     */
    static boolean covers(float x, float y, float reach, float left, float top, float width, float scale,
                          boolean leverLeft) {
        final float right = left + width, lever = leverLeft ? left : right - LEVER_W * scale;
        return touches(x, y, reach, lever, top + LEVER_TOP * scale, lever + LEVER_W * scale, top + LEVER_BOTTOM * scale)
                || touches(x, y, reach, right - ROUTE_W * scale, top + ROUTE_TOP * scale, right, top + HEIGHT * scale)
                || touches(x, y, reach, left, top + MENU_TOP * scale, left + MENU_W * scale, top + HEIGHT * scale);
    }

    private static boolean touches(float x, float y, float reach, float l, float t, float r, float b) {
        final float dx = x - Math.max(l, Math.min(r, x)), dy = y - Math.max(t, Math.min(b, y));
        return dx * dx + dy * dy < reach * reach;
    }
}
