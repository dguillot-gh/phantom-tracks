package com.ntrrecomp.engine;

import org.junit.Test;

import static org.junit.Assert.*;

/** The volumes' bar: which step a finger is on, and when a finger drags it instead of scrolling the list. */
public class LevelBarTest {
    @Test
    public void theStepUnderTheFinger() {
        for (int i = 0; i <= 10; i++) assertEquals(i, LevelBar.levelAt(12 + 20 * i, 12, 200, 11));
        assertEquals(5, LevelBar.levelAt(12 + 109, 12, 200, 11));
        assertEquals(6, LevelBar.levelAt(12 + 111, 12, 200, 11));
        assertEquals(0, LevelBar.levelAt(-500, 12, 200, 11));  // (past the ends)
        assertEquals(10, LevelBar.levelAt(5000, 12, 200, 11));
        assertEquals(10, LevelBar.levelAt(50, 12, 0, 11));  // (not laid out yet: no division by nothing)
    }

    @Test
    public void onlyASidewaysDragMovesIt() {
        assertFalse(LevelBar.sideways(5, 0, 8));
        assertTrue(LevelBar.sideways(-9, 2, 8));
        assertFalse(LevelBar.sideways(9, 30, 8));
        assertFalse(LevelBar.sideways(0, 60, 8));
    }
}
