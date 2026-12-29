package com.ntrrecomp.engine;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;

import java.util.function.IntConsumer;

/**
 * A level in steps along a bar: the volumes, in the in-game menu and in the launcher. A finger drags it sideways or taps
 * on it; a finger that goes up or down over it scrolls the list instead, and moves nothing here. Told at each step while
 * it moves (onMove), and once when it is let go (onKeep: the time to store it).
 */
final class LevelBar extends View {
    private final int steps, accent, trackColour, knobColour;
    private final float u;  // one dp
    private final int slop;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int level, before;
    private float downX, downY;
    private boolean dragging, passedBy;  // (passedBy: this finger went up or down first, and is not for the bar)

    IntConsumer onMove = i -> { }, onKeep = i -> { };
    Runnable onTouched = () -> { };

    LevelBar(Context c, int steps, int level, int accent, int trackColour, int knobColour, float u) {
        super(c);
        this.steps = steps;
        this.level = level;
        this.accent = accent;
        this.trackColour = trackColour;
        this.knobColour = knobColour;
        this.u = u;
        slop = ViewConfiguration.get(c).getScaledTouchSlop();
        setFocusable(true);
        if (android.os.Build.VERSION.SDK_INT >= 26) setDefaultFocusHighlightEnabled(false);  // (the ring round the knob is the mark)
    }

    /** The step nearest to x on a bar that starts at `left` and is `width` long. */
    static int levelAt(float x, float left, float width, int steps) {
        final int at = Math.round((x - left) / Math.max(width, 1f) * (steps - 1));
        return Math.max(0, Math.min(steps - 1, at));
    }

    /** A drag is sideways: past the slop, and further across than up or down. */
    static boolean sideways(float dx, float dy, float slop) {
        return Math.abs(dx) > slop && Math.abs(dx) > Math.abs(dy);
    }

    private float left() { return 12 * u; }
    private float length() { return getWidth() - 24 * u; }

    private void moveTo(int to) {
        if (to == level) return;
        level = to;
        invalidate();
        onMove.accept(level);
    }

    /** One step down (-1) or up (+1), kept at once. */
    void step(int by) {
        final int to = Math.max(0, Math.min(steps - 1, level + by));
        if (to == level) return;
        moveTo(to);
        onKeep.accept(level);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = e.getX();
                downY = e.getY();
                before = level;
                dragging = passedBy = false;
                onTouched.run();
                return true;
            case MotionEvent.ACTION_MOVE:
                if (!dragging && !passedBy) {
                    final float dx = e.getX() - downX, dy = e.getY() - downY;
                    dragging = sideways(dx, dy, slop);
                    passedBy = !dragging && Math.abs(dy) > slop;  // (also where the list is too short to scroll)
                    if (dragging) getParent().requestDisallowInterceptTouchEvent(true);  // (the list stays where it is from here on)
                }
                if (dragging) moveTo(levelAt(e.getX(), left(), length(), steps));
                return true;
            case MotionEvent.ACTION_UP:
                if (!passedBy) moveTo(levelAt(e.getX(), left(), length(), steps));  // (a tap too)
                performClick();
                letGo();
                return true;
            case MotionEvent.ACTION_CANCEL:  // (the list took the finger, or the window went away)
                letGo();
                return true;
            default:
                return true;
        }
    }

    private void letGo() {
        dragging = false;
        if (level != before) onKeep.accept(level);
        before = level;
    }

    @Override public boolean performClick() { return super.performClick(); }

    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (code != KeyEvent.KEYCODE_DPAD_LEFT && code != KeyEvent.KEYCODE_DPAD_RIGHT) return super.onKeyDown(code, e);
        step(code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1);
        return true;
    }

    @Override protected void onFocusChanged(boolean gain, int direction, android.graphics.Rect from) {
        super.onFocusChanged(gain, direction, from);
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        final float x = left(), w = length(), cy = getHeight() / 2f, at = x + w * level / (steps - 1);
        paint.setColor(trackColour);
        c.drawRoundRect(x, cy - 3 * u, x + w, cy + 3 * u, 3 * u, 3 * u, paint);
        paint.setColor(accent);
        if (level > 0) c.drawRoundRect(x, cy - 3 * u, at, cy + 3 * u, 3 * u, 3 * u, paint);
        if (isFocused()) c.drawCircle(at, cy, 12 * u, paint);
        paint.setColor(knobColour);
        c.drawCircle(at, cy, 9 * u, paint);
    }
}
