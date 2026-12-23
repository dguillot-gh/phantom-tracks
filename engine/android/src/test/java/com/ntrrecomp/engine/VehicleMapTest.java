package com.ntrrecomp.engine;

import org.junit.Test;

import static org.junit.Assert.*;

/** The same cases as engine/tests/test_vehicle_binds.cpp: the phone and the PC read one map the same way. */
public class VehicleMapTest {
    private static final String TRAIN = "none:82,none:81,left:80,right:79,west:44,south:9,north:21";

    private static String train(String text) {
        return VehicleMap.parse(VehicleMap.TRAIN, text).toString();
    }

    @Test
    public void defaults() {
        assertEquals(TRAIN, train(null));
        assertEquals("none:82,none:81,west:44,south:9,north:21", VehicleMap.parse(VehicleMap.BOAT, null).toString());
    }

    @Test
    public void mapSavedBeforeFireAndRoute() {
        assertEquals(TRAIN, train("none:82,none:81,left:80,right:79,west:44"));
        assertEquals(TRAIN, train("up:82,down:81,left:80,right:79,west:44"));
        assertEquals("north:28,down:81,none:0,rb:79,west:44,south:9,none:21",
                train("north:28, down:81,none:0,rb:79,west:44"));
        // The whistle on A (and F): Fire gets what it left; nothing when that is taken too.
        assertEquals("none:82,none:81,left:80,right:79,south:9,west:44,north:21",
                train("none:82,none:81,left:80,right:79,south:9"));
        assertEquals("none:82,none:81,west:80,right:79,south:44,none:9,north:21",
                train("none:82,none:81,west:80,right:79,south:44"));
    }

    @Test
    public void bindSwaps() {
        final VehicleMap m = VehicleMap.parse(VehicleMap.TRAIN, null);
        m.bind(4, "south");
        assertEquals("none:82,none:81,left:80,right:79,south:44,west:9,north:21", m.toString());
        assertEquals(m.toString(), train(m.toString()));
    }
}
