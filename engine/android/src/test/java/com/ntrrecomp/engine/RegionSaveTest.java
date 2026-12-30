package com.ntrrecomp.engine;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import static org.junit.Assert.*;

public class RegionSaveTest {
    @org.junit.BeforeClass public static void configureRegions() {
        RegionalFiles.configure("rom/azee.nds", "saves/azee.sav", "AZEE", "AZEP", "AZEK");
    }

    @Rule public TemporaryFolder temp = new TemporaryFolder();
    private static final String LEGACY = "saves/azee.sav";

    private static File put(File root, String path, byte[] bytes) throws IOException {
        File f = new File(root, path);
        Files.createDirectories(f.getParentFile().toPath());
        Files.write(f.toPath(), bytes);
        return f;
    }

    private static File rom(File root, String code) throws IOException {
        return put(root, "rom/azee.nds", ("............" + code).getBytes(StandardCharsets.US_ASCII));
    }

    @Test public void legacyFollowsOnlyFirstInstalledRegion() throws Exception {
        for (String code : new String[]{"AZEK", "AZEP"}) {
            File root = temp.newFolder(code);
            byte[] bytes = new byte[524288];
            bytes[45] = 19;
            File original = put(root, LEGACY, bytes);
            File copy = RegionSave.resolve(root, rom(root, code), LEGACY);
            assertEquals("AZEK".equals(code) ? "azek.sav" : "azep.sav", copy.getName());
            assertArrayEquals(bytes, Files.readAllBytes(copy.toPath()));
            assertArrayEquals(bytes, Files.readAllBytes(original.toPath()));
            assertFalse(RegionSave.resolve(root, rom(root, "AZEE"), LEGACY).exists());
            assertFalse(RegionSave.resolve(root, rom(root, code.equals("AZEK") ? "AZEP" : "AZEK"), LEGACY).exists());
            Files.delete(copy.toPath());
            assertFalse(RegionSave.resolve(root, rom(root, code), LEGACY).exists());
        }
    }

    @Test public void replacementBeforeFirstLaunchPinsUs() throws Exception {
        File root = temp.newFolder();
        File original = put(root, LEGACY, new byte[524288]);
        RegionSave.prepare(root, rom(root, "AZEE"));
        assertFalse(RegionSave.resolve(root, rom(root, "AZEK"), LEGACY).exists());
        assertEquals(original, RegionSave.resolve(root, rom(root, "AZEE"), LEGACY));
    }

    @Test public void noInstalledRomDoesNotAdoptIncomingRegion() throws Exception {
        File root = temp.newFolder();
        put(root, LEGACY, new byte[524288]);
        RegionSave.prepare(root, new File(root, "rom/azee.nds"));
        for (String code : new String[]{"AZEK", "AZEP", "AZEE"})
            assertFalse(RegionSave.resolve(root, rom(root, code), LEGACY).exists());
    }

    @Test public void existingSaveWinsAndStIsUnchanged() throws Exception {
        File root = temp.newFolder();
        put(root, LEGACY, new byte[524288]);
        put(root, "saves/azek.sav", new byte[]{7});
        File current = RegionSave.resolve(root, rom(root, "AZEK"), LEGACY);
        assertArrayEquals(new byte[]{7}, Files.readAllBytes(current.toPath()));
        assertEquals(new File(root, "saves/bkie.sav"),
                RegionSave.resolve(root, new File(root, "missing"), "saves/bkie.sav"));
    }

    @Test public void unknownHeaderFailsClosed() throws Exception {
        File root = temp.newFolder();
        assertThrows(IOException.class, () -> RegionSave.resolve(root, rom(root, "XXXX"), LEGACY));
    }

    @Test public void transferUsesProviderRomAndRejectsCollision() throws Exception {
        File stage = temp.newFolder(), target = temp.newFolder();
        rom(stage, "AZEP");
        put(stage, LEGACY, new byte[524288]);
        rom(target, "AZEK");
        RegionSave.commitTransfer(stage, target);
        assertTrue(new File(target, "saves/azep.sav").isFile());
        assertFalse(new File(target, "saves/azek.sav").exists());
        put(stage, "saves/azep.sav", new byte[]{1});
        assertThrows(IOException.class, () -> RegionSave.commitTransfer(stage, target));
        assertEquals(524288, new File(target, "saves/azep.sav").length());
    }

    @Test public void unlabelledBundleCannotInheritRecipientRegion() throws Exception {
        File stage = temp.newFolder(), target = temp.newFolder();
        put(stage, LEGACY, new byte[524288]);
        File installed = rom(target, "AZEK");
        RegionSave.commitTransfer(stage, target);
        assertFalse(RegionSave.resolve(target, installed, LEGACY).exists());
        assertFalse(RegionSave.resolve(target, rom(target, "AZEE"), LEGACY).exists());
        assertEquals(524288, new File(target, LEGACY).length());
    }

    @Test public void newUsSaveSurvivesSwitchWithoutSeedingKorea() throws Exception {
        File root = temp.newFolder();
        File installed = rom(root, "AZEE");
        File us = RegionSave.resolve(root, installed, LEGACY);
        assertEquals(new File(root, LEGACY), us);
        put(root, LEGACY, new byte[524288]);
        RegionSave.prepare(root, installed);
        assertFalse(RegionSave.resolve(root, rom(root, "AZEK"), LEGACY).exists());
        assertEquals(us, RegionSave.resolve(root, rom(root, "AZEE"), LEGACY));
    }

    @Test public void importKeepsPreviousSaveAndRetiresOnlyThisRegionsResume() throws Exception {
        File root = temp.newFolder();
        File save = put(root, "saves/azek.sav", new byte[]{1});
        File states = new File(root, "states/azek");
        File us = put(root, "states/azee/resume.state", new byte[]{3});
        String[] files = {"resume.state", "resume.png", "resume_bottom.png", "resume.txt", "resume.hdtext"};
        for (String name : files) put(states, name, new byte[]{4});
        RegionSave.importFile(put(root, "saves/in.tmp", new byte[]{2}), save, states, "test");
        assertArrayEquals(new byte[]{1}, Files.readAllBytes(new File(save + ".bak-test").toPath()));
        assertArrayEquals(new byte[]{2}, Files.readAllBytes(save.toPath()));
        assertTrue(us.exists());
        for (String name : files) {
            assertFalse(new File(states, name).exists());
            assertTrue(new File(states, name + ".bak-test").exists());
        }
    }

    @Test public void collisionRestoresResumeAndLeavesCartridgeUntouched() throws Exception {
        File root = temp.newFolder();
        File save = put(root, "saves/azek.sav", new byte[]{1});
        File state = put(root, "states/azek/resume.state", new byte[]{3});
        File text = put(root, "states/azek/resume.hdtext", new byte[]{4});
        File collision = put(root, "states/azek/resume.hdtext.bak-test", new byte[]{5});
        try {
            RegionSave.importFile(put(root, "saves/in.tmp", new byte[]{2}), save, state.getParentFile(), "test");
            fail("existing backup");
        } catch (IOException expected) {
            assertArrayEquals(new byte[]{1}, Files.readAllBytes(save.toPath()));
            assertArrayEquals(new byte[]{3}, Files.readAllBytes(state.toPath()));
            assertArrayEquals(new byte[]{4}, Files.readAllBytes(text.toPath()));
            assertArrayEquals(new byte[]{5}, Files.readAllBytes(collision.toPath()));
        }
    }
}
