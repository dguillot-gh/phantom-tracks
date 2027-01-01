package com.ntrrecomp.engine;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.List;

import static org.junit.Assert.*;

public class MigrateTest {
    @org.junit.BeforeClass public static void configureRegions() {
        RegionalFiles.configure("rom/azee.nds", "saves/azee.sav", "AZEE", "AZEP", "AZEK");
    }

    @Rule
    public final TemporaryFolder tmp = new TemporaryFolder();

    private File writeRom(File f, String code, int crcLo, int crcHi) throws IOException {
        final byte[] b = new byte[0x200];
        final byte[] c = code.getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(c, 0, b, 12, 4);
        b[0x15E] = (byte) crcLo;
        b[0x15F] = (byte) crcHi;
        f.getParentFile().mkdirs();
        try (FileOutputStream out = new FileOutputStream(f)) {
            out.write(b);
        }
        return f;
    }

    private void writeState(File files, int slot, int id, String when, long mtime) throws IOException {
        final File dir = new File(files, "states");
        dir.mkdirs();
        final File st = new File(dir, String.format("slot-%02d.state", slot));
        final byte[] hdr = new byte[12];
        // kStateMagic = 0x5354524Eu in little-endian
        hdr[0] = 0x4E; hdr[1] = 0x52; hdr[2] = 0x54; hdr[3] = 0x53;
        hdr[4] = 1;
        hdr[8] = (byte) id;
        hdr[9] = (byte) (id >>> 8);
        hdr[10] = (byte) (id >>> 16);
        hdr[11] = (byte) (id >>> 24);
        try (FileOutputStream out = new FileOutputStream(st)) {
            out.write(hdr);
        }
        st.setLastModified(mtime);
        if (when != null) {
            try (FileOutputStream out = new FileOutputStream(new File(dir, String.format("slot-%02d.txt", slot)))) {
                out.write(when.getBytes(StandardCharsets.UTF_8));
            }
        }
    }

    @Test
    public void romIdGameCodeAndStateId() throws IOException {
        final File rom = writeRom(new File(tmp.getRoot(), "azee.nds"), "AZEE", 0x12, 0x34);
        assertEquals("AZEE", Migrate.gameCode(rom));
        final int expected = (('A' & 0xFF) | (('Z' & 0xFF) << 8) | (('E' & 0xFF) << 16) | (('E' & 0xFF) << 24))
                ^ ((0x12 | (0x34 << 8)) << 16);
        assertEquals(expected, Migrate.romId(rom));

        final File files = tmp.newFolder("files");
        writeState(files, 1, expected, "now", 1000L);
        assertEquals(expected, Migrate.stateId(new File(files, "states/slot-01.state")));
        assertEquals(0, Migrate.stateId(new File(files, "states/missing.state")));
    }

    @Test
    public void foreignStatesSortedAndFiltered() throws IOException {
        final File files = tmp.newFolder("files");
        final File current = writeRom(new File(files, "rom/azee.nds"), "AZEE", 0x01, 0x00);
        final File other = writeRom(new File(tmp.getRoot(), "other.nds"), "AZEE", 0x99, 0x88);
        final File eur = writeRom(new File(tmp.getRoot(), "other_game.nds"), "BKIE", 0x77, 0x66);
        final int curId = Migrate.romId(current);
        final int otherId = Migrate.romId(other);
        final int eurId = Migrate.romId(eur);

        writeState(files, 1, curId, "same", 1000L);
        writeState(files, 2, otherId, "older", 2000L);
        writeState(files, 5, otherId, "newer", 5000L);
        writeState(files, 6, eurId, "wrong-region", 9000L);
        Migrate.keepPrevious(files, other, "0000");
        RegionStates.prepare(files, current);

        final List<Migrate.Foreign> found = Migrate.foreign(files, current);
        assertEquals(2, found.size());
        assertEquals(5, found.get(0).slot);
        assertEquals("newer", found.get(0).when);
        assertEquals(2, found.get(1).slot);
        assertEquals("older", found.get(1).when);
    }

    @Test
    public void regionalStatesAreCopiedOnce() throws IOException {
        File root = tmp.newFolder("regional");
        File kr = writeRom(new File(root, "rom/azee.nds"), "AZEK", 0x12, 0x34);
        File us = writeRom(new File(root, "rom/us.nds"), "AZEE", 0x01, 0x02);
        writeState(root, 1, Migrate.romId(kr), "kr", 1000L);
        writeState(root, 2, Migrate.romId(us), "us", 2000L);
        File resume = new File(root, "states/resume.state");
        java.nio.file.Files.copy(new File(root, "states/slot-01.state").toPath(), resume.toPath());
        File dst = RegionStates.prepare(root, kr);
        assertEquals(new File(root, "states/azek"), dst);
        assertTrue(new File(dst, "slot-01.txt").isFile());
        assertFalse(new File(dst, "slot-02.state").exists());
        assertTrue(new File(dst, "resume.state").delete());
        assertFalse(new File(RegionStates.prepare(root, kr), "resume.state").exists());
        File other = RegionStates.prepare(root, us);
        assertFalse(new File(other, "resume.state").exists());
        assertTrue(new File(other, "slot-02.state").isFile());
        assertTrue(resume.isFile());
    }

    @Test
    public void legacyBundleAfterLauncherRefreshRestoresOnlyMatchingIncomingStates() throws IOException {
        File dst = tmp.newFolder(), src = tmp.newFolder();
        File rom = writeRom(new File(dst, "rom/azee.nds"), "AZEK", 1, 2);
        File region = RegionStates.prepare(dst, rom);
        assertTrue(region.isDirectory());
        writeState(src, 1, Migrate.romId(rom), "now", 1000);
        writeState(src, 2, Migrate.romId(rom) + 1, "other", 2000);
        Files.copy(new File(src, "states/slot-01.state").toPath(), new File(src, "states/resume.state").toPath());
        Files.write(new File(src, "states/resume.hdtext").toPath(), new byte[]{42});
        ByteArrayOutputStream zip = new ByteArrayOutputStream();
        SuiteImporter.exportBundle(src, null, zip);
        assertTrue(SuiteImporter.importBundle(new ByteArrayInputStream(zip.toByteArray()), dst, null).ok);
        assertEquals(Migrate.romId(rom), Migrate.stateId(new File(region, "resume.state")));
        assertArrayEquals(new byte[]{42}, Files.readAllBytes(new File(region, "resume.hdtext").toPath()));
        assertTrue(new File(region, "slot-01.txt").isFile());
        assertFalse(new File(region, "slot-02.state").exists());
        assertTrue(new File(dst, "states/slot-02.state").isFile());
        assertTrue(new File(region, "resume.state").delete());
        assertFalse(new File(RegionStates.prepare(dst, rom), "resume.state").exists());
    }

    @Test
    public void importedFlatStateCannotOverwriteLocalOrBundledRegionalState() throws IOException {
        File dst = tmp.newFolder(), src = tmp.newFolder();
        File rom = writeRom(new File(dst, "rom/azee.nds"), "AZEK", 1, 2);
        File region = RegionStates.prepare(dst, rom);
        File local = new File(region, "slot-01.state");
        Files.write(local.toPath(), new byte[]{1});
        writeState(src, 1, Migrate.romId(rom), "old", 1000);
        assertTrue(new File(src, "saves").mkdir());
        Files.write(new File(src, "saves/azek.sav").toPath(), new byte[]{2});
        ByteArrayOutputStream zip = new ByteArrayOutputStream();
        SuiteImporter.exportBundle(src, null, zip);
        assertThrows(IOException.class, () -> SuiteImporter.importBundle(
                new ByteArrayInputStream(zip.toByteArray()), dst, null));
        assertArrayEquals(new byte[]{1}, Files.readAllBytes(local.toPath()));
        assertFalse(new File(dst, "saves/azek.sav").exists());
        assertFalse(new File(dst, "states/slot-01.state").exists());
        assertTrue(local.delete());
        assertTrue(new File(src, "states/azek").mkdir());
        Files.write(new File(src, "states/azek/slot-01.state").toPath(), new byte[]{3});
        zip.reset();
        SuiteImporter.exportBundle(src, null, zip);
        assertTrue(SuiteImporter.importBundle(new ByteArrayInputStream(zip.toByteArray()), dst, null).ok);
        assertArrayEquals(new byte[]{3}, Files.readAllBytes(local.toPath()));
        assertFalse(new File(region, "slot-01.txt").exists());
    }

    @Test
    public void keepPreviousAndRomFor() throws IOException {
        final File files = tmp.newFolder("files");
        final File oldRom = writeRom(new File(tmp.getRoot(), "old.nds"), "BKIE", 0x11, 0x22);
        final String sha = Migrate.sha1(oldRom);
        Migrate.keepPrevious(files, oldRom, sha); // skipped when same sha1
        assertFalse(new File(Migrate.previousDir(files), sha + ".nds").exists());

        Migrate.keepPrevious(files, oldRom, "0000");
        final File kept = new File(Migrate.previousDir(files), sha + ".nds");
        assertTrue(kept.isFile());

        final File current = writeRom(new File(files, "rom/bkie.nds"), "BKIE", 0x33, 0x44);
        assertEquals(kept, Migrate.romFor(files, Migrate.romId(oldRom), current));
        assertNull(Migrate.romFor(files, 0x12345678, current));
    }
}
