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
        final String boat = "none:82,none:81,west:44,south:9,north:21,none:80,none:79";
        assertEquals(boat, VehicleMap.parse(VehicleMap.BOAT, null).toString());
        // (saved before free sailing's two)
        assertEquals(boat, VehicleMap.parse(VehicleMap.BOAT, "none:82,none:81,west:44,south:9,north:21").toString());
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
    public void salvageFollowsOnFoot() {
        final PadMap foot = new PadMap();
        assertEquals("none:0,none:0,none:0,none:0,none:0", VehicleMap.parse(VehicleMap.SALVAGE, null).toString());
        final VehicleMap m = VehicleMap.parse(VehicleMap.SALVAGE, null).following(foot);
        assertEquals("left:0,right:0,down:0,up:0,east:0", m.toString());
        m.bind(4, "south");
        m.bind(0, "lb");
        assertEquals("lb:0,right:0,down:0,up:0,south:0", VehicleMap.parse(VehicleMap.SALVAGE, m.toString()).following(foot).toString());
        // (Up and Down on the first two stay: the train's old default is not the arm's)
        assertEquals("up:0,down:0,left:0,right:0,east:0", VehicleMap.parse(VehicleMap.SALVAGE, "up:0,down:0,left:0,right:0,east:0").toString());
    }

    @Test
    public void bindSwaps() {
        final VehicleMap m = VehicleMap.parse(VehicleMap.TRAIN, null);
        m.bind(4, "south");
        assertEquals("none:82,none:81,left:80,right:79,south:44,west:9,north:21", m.toString());
        assertEquals(m.toString(), train(m.toString()));
    }
}
