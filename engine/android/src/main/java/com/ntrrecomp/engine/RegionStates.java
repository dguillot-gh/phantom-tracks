package com.ntrrecomp.engine;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Locale;

/** Keep the old flat directory intact. Publish each PH region's directory once. */
final class RegionStates {
    private RegionStates() {}

    static File directory(File files, File rom) {
        File root = new File(files, "states");
        String code = Migrate.gameCode(rom);
        return RegionalFiles.get().known(code) ? new File(root, code.toLowerCase(Locale.ROOT)) : root;
    }

    // A launcher refresh may already have initialized the destination's region.
    // Migrate only the incoming flat files, before checking conflicts. A regional
    // copy in the bundle is authoritative, including any intentionally empty slots.
    static void stageImport(File stage, File files) throws IOException {
        if (!new File(stage, "states").isDirectory()) return;
        File rom = new File(stage, RegionalFiles.get().rom);
        if (!rom.isFile()) rom = new File(files, RegionalFiles.get().rom);
        if (directory(files, rom).isDirectory()) prepare(stage, rom);
    }

    static synchronized File prepare(File files, File rom) throws IOException {
        File root = new File(files, "states");
        File target = directory(files, rom);
        if (target.equals(root) || target.exists()) return target;
        int id = Migrate.romId(rom);
        if (id == 0) return target;
        File stage = null;
        try {
            Files.createDirectories(root.toPath());
            stage = Files.createTempDirectory(root.toPath(), ".upgrade-").toFile();
            File[] entries = root.listFiles();
            if (entries == null) throw new IOException("Cannot enumerate save states");
            for (File state : entries) {
                if (!state.getName().matches("(resume|slot-[0-9]{2}|autosave-[0-9]+)\\.state")
                        || !state.isFile()) continue;
                int saved = Migrate.stateId(state);
                // A previous patch of this release can still be opened via Migrate.
                if (saved != id && (saved == 0 || !state.getName().startsWith("slot-")
                        || Migrate.romFor(files, saved, rom) == null)) continue;
                String stem = state.getName().substring(0, state.getName().length() - 6);
                for (String suffix : new String[]{".state", ".txt", ".png", ".hdtext", "_bottom.png"}) {
                    File src = new File(root, stem + suffix);
                    if (!src.isFile()) continue;
                    File dest = new File(stage, src.getName());
                    Files.copy(src.toPath(), dest.toPath());
                    dest.setLastModified(src.lastModified());
                }
            }
            Files.move(stage.toPath(), target.toPath());
            stage = null;
        } finally {
            if (stage != null) {
                File[] leftovers = stage.listFiles();
                if (leftovers != null) for (File f : leftovers) f.delete();
                stage.delete();
            }
        }
        return target;
    }
}
