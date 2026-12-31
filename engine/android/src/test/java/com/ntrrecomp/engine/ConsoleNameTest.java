package com.ntrrecomp.engine;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

/** The same cases as engine/tests/test_console_name.cpp. */
public class ConsoleNameTest {
    @Test public void keepsWhatTheDsCanHold() {
        assertEquals("Link", ConsoleName.clean(null));
        assertEquals("Link", ConsoleName.clean(""));
        assertEquals("Link", ConsoleName.clean("  \u3000 "));
        assertEquals("\uB9C1\uD06C", ConsoleName.clean(" \uB9C1\uD06C\n"));
        assertEquals("ABCDEFGH", ConsoleName.clean("ABCDEFGHIJ"));
        assertEquals("ABCDEFG", ConsoleName.clean("ABCDEFG HIJ"));
        assertEquals("A B", ConsoleName.clean("A B"));
        assertEquals("AB", ConsoleName.clean("A\uD83D\uDE00B"));
        assertEquals("\uAC00\uB098\uB2E4\uB77C\uB9C8\uBC14\uC0AC\uC544",
                ConsoleName.clean("\uAC00\uB098\uB2E4\uB77C\uB9C8\uBC14\uC0AC\uC544\uC790\uCC28"));
    }
}
