package com.ntrrecomp.engine;

import android.view.KeyEvent;

import org.junit.Test;

import static org.junit.Assert.*;

public class PadMapTest {
    @Test
    public void defaultLayoutIsXbox() {
        final PadMap m = new PadMap();
        assertEquals(1, m.layout());
        assertEquals("south,east,west,north,lb,rb,start,back,up,down,left,right", m.toString());
    }

    @Test
    public void parseRecognizesNintendoXboxAndCustom() {
        final PadMap n = PadMap.parse(String.join(",", PadMap.NINTENDO));
        assertEquals(0, n.layout());

        final PadMap custom = PadMap.parse("west,none,east");
        assertEquals(2, custom.layout());
        assertEquals("west", custom.pad[0]);
        assertEquals("none", custom.pad[1]);
        assertEquals("east", custom.pad[2]);

        // Invalid tokens are ignored, leaving defaults intact.
        final PadMap bad = PadMap.parse("invalid_btn,south");
        assertEquals("south", bad.pad[0]);
        assertEquals("south", bad.pad[1]);
    }

    @Test
    public void bindSwapsWithPreviousOwner() {
        final PadMap m = new PadMap();
        assertEquals("south", m.pad[0]); // A
        assertEquals("east", m.pad[1]);  // B
        m.bind(0, "east");
        assertEquals("east", m.pad[0]);
        assertEquals("south", m.pad[1]);
    }

    @Test
    public void dsOfFollowsTheSavedMap() {
        // Nintendo: the DS's A is the right face button, B the bottom, X the top and Y the left, so the menu's
        // choose, back, save and load land on the buttons printed A, B, X and Y.
        final PadMap n = PadMap.parse(String.join(",", PadMap.NINTENDO));
        assertEquals(PadMap.DS_A, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_B)));  // east
        assertEquals(PadMap.DS_B, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_A)));  // south
        assertEquals(PadMap.DS_X, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_Y)));  // north
        assertEquals(PadMap.DS_Y, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_X)));  // west
        assertEquals(PadMap.DS_L, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_L1)));
        assertEquals(PadMap.DS_R, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_R1)));
        assertEquals(PadMap.DS_UP, n.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_DPAD_UP)));

        // Xbox is the positions the menu used to hard-code.
        final PadMap x = new PadMap();
        assertEquals(PadMap.DS_A, x.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_A)));
        assertEquals(PadMap.DS_B, x.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_B)));
        assertEquals(PadMap.DS_X, x.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_X)));
        assertEquals(PadMap.DS_Y, x.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_Y)));

        // Custom: A and L wherever they were put, an unbound button is nobody's.
        final PadMap c = PadMap.parse("west,south,none,north,up,rb,start,back,lb,down,left,right");
        assertEquals(PadMap.DS_A, c.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_X)));
        assertEquals(PadMap.DS_L, c.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_DPAD_UP)));
        assertEquals(PadMap.DS_UP, c.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_L1)));
        assertEquals(-1, c.dsOf(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_B)));
        assertEquals(-1, c.dsOf(null));
    }

    @Test
    public void labelsAndKeyCodes() {
        assertEquals("Bottom face button", PadMap.label("south"));
        assertEquals("(none)", PadMap.label("none"));
        assertEquals("(none)", PadMap.label("unknown"));
        assertEquals("south", PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_A));
        assertEquals("rb", PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_R1));
        assertEquals("leftstick", PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_THUMBL));
        assertNull(PadMap.fromKeyCode(KeyEvent.KEYCODE_BUTTON_MODE));
    }

    @Test
    public void swapAndBlow() {
        // L3 and R3 at first, and not in the text then: the same as before they could be bound.
        final PadMap m = new PadMap();
        assertTrue(m.is(PadMap.SWAP, "leftstick") && m.is(PadMap.BLOW, "rightstick"));
        assertEquals(-1, m.dsOf("leftstick"));
        assertEquals("east,south,north,west,lb,rb,start,back,up,down,left,right", PadMap.preset(PadMap.NINTENDO));
        // Blow on Y's button: Y gets R3. L on L3: the swap gets LB. (test_button_map.cpp's text)
        m.bind(PadMap.BLOW, "north");
        m.bind(PadMap.DS_L, "leftstick");
        assertEquals("south,east,west,rightstick,leftstick,rb,start,back,up,down,left,right,lb,north", m.toString());
        assertEquals(2, m.layout());
        assertEquals(PadMap.DS_L, m.dsOf("leftstick"));
        assertEquals(m.toString(), PadMap.parse(m.toString()).toString());
        // One button twice: the first's.
        assertEquals("none", PadMap.parse("south,east,west,north,lb,rb,start,back,up,down,left,right,leftstick,south").pad[PadMap.BLOW]);
        assertFalse(PadMap.parse("south,east,west,north,lb,rb,start,back,up,down,left,right,none").is(PadMap.SWAP, "none"));
    }

    @Test
    public void printedByMaker() {
        assertEquals("A", PadMap.printed("south", 0x045E));
        assertEquals("B", PadMap.printed("south", 0x057E));
        assertEquals("L1", PadMap.printed("lb", 0x054C));
        assertEquals("R3", PadMap.printed("rightstick", 0));
        assertEquals("", PadMap.printed("none", 0));
    }
}
