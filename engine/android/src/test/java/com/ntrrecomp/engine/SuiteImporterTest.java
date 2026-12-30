package com.ntrrecomp.engine;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

import static org.junit.Assert.*;

public class SuiteImporterTest {
    @org.junit.BeforeClass public static void configureRegions() {
        RegionalFiles.configure("rom/azee.nds", "saves/azee.sav", "AZEE", "AZEP", "AZEK");
    }

    @Rule
    public final TemporaryFolder tmp = new TemporaryFolder();

    private static void writeBytes(File f, byte[] data) throws IOException {
        f.getParentFile().mkdirs();
        try (FileOutputStream out = new FileOutputStream(f)) {
            out.write(data);
        }
    }

    private static byte[] readBytes(File f) throws IOException {
        try (FileInputStream in = new FileInputStream(f)) {
            final ByteArrayOutputStream bos = new ByteArrayOutputStream();
            final byte[] buf = new byte[4096];
            int n;
            while ((n = in.read(buf)) > 0) bos.write(buf, 0, n);
            return bos.toByteArray();
        }
    }

    @Test
    public void exportAndImportBundleRoundTripIsByteIdenticalAndExcludesRom() throws IOException {
        final File srcFiles = tmp.newFolder("src_files");
        final byte[] savData = new byte[] {0x01, 0x02, 0x03, 0x55, (byte) 0xAA};
        final byte[] stateData = "NTRS_STATE_PAYLOAD".getBytes(StandardCharsets.UTF_8);
        final byte[] prefsData = "<map><boolean name=\"gpu\" value=\"true\" /></map>".getBytes(StandardCharsets.UTF_8);

        writeBytes(new File(srcFiles, "saves/azee.sav"), savData);
        writeBytes(new File(srcFiles, "states/slot-01.state"), stateData);
        writeBytes(new File(srcFiles, "rom/azee.nds"), "SHOULD_NOT_EXPORT".getBytes(StandardCharsets.UTF_8));
        final File srcPrefs = new File(tmp.getRoot(), "ph_pad.xml");
        writeBytes(srcPrefs, prefsData);

        final ByteArrayOutputStream zipOut = new ByteArrayOutputStream();
        final int exported = SuiteImporter.exportBundle(srcFiles, srcPrefs, zipOut);
        assertEquals(3, exported);

        final File dstFiles = tmp.newFolder("dst_files");
        final File dstPrefs = new File(tmp.getRoot(), "dst_prefs/ph_pad.xml");
        final SuiteImporter.ImportResult res = SuiteImporter.importBundle(
                new ByteArrayInputStream(zipOut.toByteArray()), dstFiles, dstPrefs);

        assertTrue(res.ok);
        assertEquals(3, res.filesCopied);
        assertFalse(res.romCopied);
        assertTrue(SuiteImporter.isImported(dstFiles));
        assertArrayEquals(savData, readBytes(new File(dstFiles, "saves/azee.sav")));
        assertArrayEquals(stateData, readBytes(new File(dstFiles, "states/slot-01.state")));
        assertArrayEquals(prefsData, readBytes(dstPrefs));
        assertFalse(new File(dstFiles, "rom/azee.nds").exists());
        // Source files remain untouched.
        assertTrue(new File(srcFiles, "saves/azee.sav").isFile());
    }

    @Test
    public void flatAndRegionalStatesRoundTripWithoutMixingOrRecursing() throws IOException {
        final File src = tmp.newFolder("regions");
        final File dst = tmp.newFolder("restored");
        final String[] paths = {"states/resume.state", "states/azek/resume.state", "states/azee/resume.state",
                "states/azep/resume.state", "states/azek/resume_bottom.png", "states/azee/slot-01.hdtext",
                "states/azep/autosave-1.txt"};
        for (String path : paths) {
            assertTrue(SuiteImporter.isAllowedProviderPath(path));
            writeBytes(new File(src, path), path.getBytes(StandardCharsets.UTF_8));
        }
        for (String path : new String[] {"states/other/x", "states/azek/sub/x", "saves/azek/x", "states/azek/x.tmp"})
            writeBytes(new File(src, path), new byte[] {1});
        final ByteArrayOutputStream zip = new ByteArrayOutputStream();
        assertEquals(paths.length, SuiteImporter.exportBundle(src, null, zip));
        final SuiteImporter.ImportResult result = SuiteImporter.importBundle(
                new ByteArrayInputStream(zip.toByteArray()), dst, null);
        assertTrue(result.message, result.ok);
        assertEquals(paths.length, result.filesCopied);
        for (String path : paths)
            assertArrayEquals(path.getBytes(StandardCharsets.UTF_8), readBytes(new File(dst, path)));
    }

    @Test
    public void conflictingStateOrSidecarStopsImportBeforeInstallingSave() throws IOException {
        final File src = tmp.newFolder("conflict");
        writeBytes(new File(src, "saves/azek.sav"), new byte[]{1});
        writeBytes(new File(src, "states/azek/resume.state"), new byte[]{2});
        writeBytes(new File(src, "states/azek/resume.hdtext"), new byte[]{3});
        final ByteArrayOutputStream zip = new ByteArrayOutputStream();
        assertEquals(3, SuiteImporter.exportBundle(src, null, zip));
        for (String suffix : new String[]{"state", "hdtext"}) {
            final File dst = tmp.newFolder();
            final File existing = new File(dst, "states/azek/resume." + suffix);
            writeBytes(existing, new byte[]{9});
            final IOException error = assertThrows(IOException.class, () -> SuiteImporter.importBundle(
                    new ByteArrayInputStream(zip.toByteArray()), dst, null));
            assertTrue(error.getMessage(), error.getMessage().contains(existing.getName()));
            assertArrayEquals(new byte[]{9}, readBytes(existing));
            assertFalse(new File(dst, "saves/azek.sav").exists());
            assertFalse(SuiteImporter.isImported(dst));
            assertFalse(new File(dst, "migrate_stage").exists());
        }
    }

    @Test
    public void koreanBundleKeepsUsResumeAndSaveInDestination() throws IOException {
        final File src = tmp.newFolder("korean");
        final File dst = tmp.newFolder("us");
        writeBytes(new File(src, "saves/azek.sav"), new byte[]{1});
        writeBytes(new File(src, "states/azek/resume.state"), new byte[]{2});
        writeBytes(new File(dst, "saves/azee.sav"), new byte[]{3});
        writeBytes(new File(dst, "states/azee/resume.state"), new byte[]{4});
        writeBytes(new File(dst, "rom/azee.nds"), "............AZEE".getBytes(StandardCharsets.US_ASCII));
        final ByteArrayOutputStream zip = new ByteArrayOutputStream();
        assertEquals(2, SuiteImporter.exportBundle(src, null, zip));
        assertTrue(SuiteImporter.importBundle(new ByteArrayInputStream(zip.toByteArray()), dst, null).ok);
        assertArrayEquals(new byte[]{1}, readBytes(new File(dst, "saves/azek.sav")));
        assertArrayEquals(new byte[]{2}, readBytes(new File(dst, "states/azek/resume.state")));
        assertArrayEquals(new byte[]{3}, readBytes(new File(dst, "saves/azee.sav")));
        assertArrayEquals(new byte[]{4}, readBytes(new File(dst, "states/azee/resume.state")));
    }

    @Test
    public void providerRejectsDifferentRomBeforePublishingData() throws IOException {
        final File dst = tmp.newFolder();
        final File installed = new File(dst, "rom/azee.nds");
        final byte[] original = "............AZEE0".getBytes(StandardCharsets.US_ASCII);
        writeBytes(installed, original);
        for (String release : new String[] {"AZEK0", "AZEE1"}) {
            final File stage = tmp.newFolder();
            writeBytes(new File(stage, "rom/azee.nds"), ("............" + release).getBytes(StandardCharsets.US_ASCII));
            writeBytes(new File(stage, "saves/azee.sav"), new byte[]{1});
            writeBytes(new File(stage, "states/azee/resume.state"), new byte[]{2});
            IOException error = assertThrows(IOException.class, () -> SuiteImporter.commitStage(stage, dst, null));
            assertTrue(error.getMessage(), error.getMessage().contains("azee.nds"));
            assertArrayEquals(original, readBytes(installed));
            assertFalse(new File(dst, "saves").exists());
            assertFalse(new File(dst, "states").exists());
        }
    }

    @Test
    public void providerInstallsMissingRomAndReusesIdenticalRom() throws IOException {
        final File dst = tmp.newFolder();
        final File installed = new File(dst, "rom/azee.nds");
        final byte[] rom = "............AZEK".getBytes(StandardCharsets.US_ASCII);
        final File first = tmp.newFolder();
        writeBytes(new File(first, "rom/azee.nds"), rom);
        assertEquals(0, SuiteImporter.commitStage(first, dst, null));
        assertArrayEquals(rom, readBytes(installed));
        assertTrue(installed.setLastModified(1600000000000L));
        final long stamp = installed.lastModified();
        final File second = tmp.newFolder();
        writeBytes(new File(second, "rom/azee.nds"), rom);
        writeBytes(new File(second, "saves/azek.sav"), new byte[]{3});
        assertEquals(1, SuiteImporter.commitStage(second, dst, null));
        assertEquals(stamp, installed.lastModified());
        assertArrayEquals(new byte[]{3}, readBytes(new File(dst, "saves/azek.sav")));
    }

    @Test
    public void providerAllowsOnlyExpectedStateDirectories() {
        for (String path : new String[] {"states/azek/../x", "/states/azek/x", "states/azek/sub/x",
                "states/other/x", "states/azek/", "states/azek/.", "states/azek/a\\b", "saves/azek/x"})
            assertFalse(path, SuiteImporter.isAllowedProviderPath(path));
        assertTrue(SuiteImporter.isAllowedProviderPath("rom/azee.nds"));
    }

    @Test
    public void importBundleRejectsUnlistedFiles() throws IOException {
        final ByteArrayOutputStream zipOut = new ByteArrayOutputStream();
        try (ZipOutputStream zos = new ZipOutputStream(zipOut)) {
            zos.putNextEntry(new ZipEntry("saves/azee.sav"));
            zos.write("TAMPERED_SAVE".getBytes(StandardCharsets.UTF_8));
            zos.closeEntry();

            zos.putNextEntry(new ZipEntry("manifest.json"));
            zos.write("{\"version\":1,\"files\":[]}".getBytes(StandardCharsets.UTF_8));
            zos.closeEntry();
        }

        final File dstFiles = tmp.newFolder("dst_unlisted");
        final byte[] originalSave = "ORIGINAL_SAVE".getBytes(StandardCharsets.UTF_8);
        writeBytes(new File(dstFiles, "saves/azee.sav"), originalSave);

        final SuiteImporter.ImportResult res = SuiteImporter.importBundle(
                new ByteArrayInputStream(zipOut.toByteArray()), dstFiles, null);

        assertFalse(res.ok);
        assertFalse(SuiteImporter.isImported(dstFiles));
        assertArrayEquals(originalSave, readBytes(new File(dstFiles, "saves/azee.sav")));
        assertFalse(new File(dstFiles, "migrate_stage").exists());
    }
}
