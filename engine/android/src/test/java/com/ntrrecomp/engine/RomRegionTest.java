package com.ntrrecomp.engine;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import static org.junit.Assert.assertEquals;

public class RomRegionTest {
    @org.junit.BeforeClass public static void configureRegions() {
        RegionalFiles.configure("rom/azee.nds", "saves/azee.sav", "AZEE", "AZEP", "AZEK");
    }

    @Rule public final TemporaryFolder tmp = new TemporaryFolder();

    private static void header(File file, String code) throws IOException {
        byte[] bytes = new byte[16];
        System.arraycopy(code.getBytes(StandardCharsets.US_ASCII), 0, bytes, 12, 4);
        Files.write(file.toPath(), bytes);
    }

    @Test public void regionTracksReplacedHeaderAtSamePath() throws IOException {
        File rom = tmp.newFile("azee.nds");
        assertEquals(RomRegion.OTHER, RomRegion.read(rom, "AZEP"));
        header(rom, "AZEK");
        assertEquals(RomRegion.KOREA, RomRegion.read(rom, "AZEP"));
        header(rom, "AZEE");
        assertEquals(RomRegion.OTHER, RomRegion.read(rom, "AZEP"));
        header(rom, "AZEP");
        assertEquals(RomRegion.EUROPE, RomRegion.read(rom, "AZEP"));
        assertEquals(RomRegion.OTHER, RomRegion.read(rom, "BKIP"));
        header(rom, "BKIP");
        assertEquals(RomRegion.EUROPE, RomRegion.read(rom, "BKIP"));
    }

    @Test public void reportLabelsDistinguishKoreanRelease() {
        assertEquals("Korea", RomRegion.label("AZEK"));
        assertEquals("USA", RomRegion.label("AZEE"));
        assertEquals("Europe", RomRegion.label("AZEP"));
        assertEquals("Japan", RomRegion.label("AZEJ"));
        assertEquals("?", RomRegion.label("????"));
    }
}
