package com.ntrrecomp.engine;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Locale;

/** Cartridge saves only. The original PH filename was shared by all releases. */
final class RegionSave {
    private RegionSave() {}

    static String gameCode(File rom) {
        return Migrate.gameCode(rom);
    }

    private static File regional(File root, String code) {
        return new File(root, "saves/" + code.toLowerCase(Locale.US) + ".sav");
    }

    // Android app data may disallow hard links. Serialize the launcher and game
    // processes and publish a complete file on the same volume, without replacement.
    private static void install(File src, File dest) throws IOException {
        File lock = new File(dest.getParentFile().getParentFile(), ".region-save.lock");
        try (RandomAccessFile file = new RandomAccessFile(lock, "rw");
             FileLock held = file.getChannel().lock()) {
            Files.move(src.toPath(), dest.toPath());
        }
    }

    private static void publish(File dest, byte[] data) throws IOException {
        Files.createDirectories(dest.getParentFile().toPath());
        File tmp = File.createTempFile("region-", ".tmp", dest.getParentFile());
        try {
            Files.write(tmp.toPath(), data);
            install(tmp, dest);
        } finally {
            tmp.delete();
        }
    }

    /** Pin ownership before replacing/removing the installed ROM. Never consult the incoming ROM. */
    static synchronized void prepare(File root, File rom) throws IOException {
        RegionalFiles policy = RegionalFiles.get();
        if (policy.legacy.isEmpty()) return;
        File legacy = new File(root, policy.legacy), owner = new File(root, policy.owner);
        if (!legacy.isFile() || owner.exists()) return;
        String code = gameCode(rom);
        if (!policy.known(code)) code = "unknown";
        if (policy.korea.equals(code) || policy.europe.equals(code)) {
            File dest = regional(root, code);
            if (!dest.exists() && legacy.length() == 512 * 1024)
                publish(dest, Files.readAllBytes(legacy.toPath()));
        }
        publish(owner, code.getBytes(StandardCharsets.US_ASCII));
    }

    static synchronized File resolve(File root, File rom, String configured) throws IOException {
        RegionalFiles policy = RegionalFiles.get();
        if (!policy.legacy.equals(configured)) return new File(root, configured);
        String code = gameCode(rom);
        if (!policy.known(code)) throw new IOException("Select a supported ROM before accessing saves.");
        prepare(root, rom);
        if (!policy.primary.equals(code)) return regional(root, code);
        File owner = new File(root, policy.owner);
        if (!owner.exists()) return new File(root, policy.legacy);
        if (owner.length() != 4 || !code.equals(new String(Files.readAllBytes(owner.toPath()),
                StandardCharsets.US_ASCII))) return new File(root, policy.alternate);
        return new File(root, policy.legacy);
    }

    // A ROM-less legacy bundle cannot establish ownership from the receiving ROM.
    static synchronized void commitTransfer(File stage, File target) throws IOException {
        RegionalFiles policy = RegionalFiles.get();
        if (policy.legacy.isEmpty()) return;
        File incoming = new File(stage, policy.rom);
        String[] paths = {policy.owner, policy.legacy, policy.alternate, policy.save(policy.korea), policy.save(policy.europe)};
        boolean relevant = incoming.isFile();
        for (String path : paths) relevant |= new File(stage, path).isFile();
        if (!relevant) return;
        prepare(target, new File(target, policy.rom));
        prepare(stage, incoming);
        for (String path : paths) {
            if (new File(stage, path).exists() && new File(target, path).exists())
                throw new IOException("Existing save or ownership record: " + path);
        }
        // Commit ownership before the old filename, even if the transfer is interrupted.
        // Both directories are private to this app on the same filesystem.
        for (String path : paths) {
            File src = new File(stage, path), dst = new File(target, path);
            if (!src.isFile()) continue;
            Files.createDirectories(dst.getParentFile().toPath());
            install(src, dst);
        }
    }

    // A stale Continue can silently restore the old cartridge save. Retire the
    // whole resume set before publishing the new save, including the second preview.
    static synchronized void importFile(File tmp, File dest, File states, String stamp) throws IOException {
        String suffix = ".bak-" + stamp;
        java.util.List<File> moved = new java.util.ArrayList<>();
        try {
            if (dest.isFile()) Files.copy(dest.toPath(), new File(dest.getPath() + suffix).toPath());
            for (String name : new String[]{"resume.state", "resume.png", "resume_bottom.png", "resume.txt", "resume.hdtext"}) {
                File src = new File(states, name);
                if (!src.exists()) continue;
                if (!src.isFile()) throw new IOException("Unexpected resume entry: " + name);
                Files.move(src.toPath(), new File(src.getPath() + suffix).toPath());
                moved.add(src);
            }
            Files.move(tmp.toPath(), dest.toPath(), java.nio.file.StandardCopyOption.ATOMIC_MOVE,
                    java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException failure) {
            // Restore resume.state last so its sidecars are present before Continue is offered.
            for (int i = moved.size() - 1; i >= 0; --i) {
                File src = moved.get(i);
                try {
                    Files.move(new File(src.getPath() + suffix).toPath(), src.toPath());
                } catch (IOException rollback) {
                    failure.addSuppressed(rollback);
                }
            }
            throw failure;
        }
    }
}
