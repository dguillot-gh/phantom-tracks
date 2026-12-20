package com.ntrrecomp.engine;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * The object cache of the optimised build (GameOptimizer), as frontend/src/obj_cache.hpp is for TinyCC and the PC's
 * clang: a C file the recompiler wrote the same as last time, compiled with the same headers by the same clang with
 * the same flags, is copied from the cache instead of compiled again.
 *
 * The key of an object is the SHA-1 of the context (the compiler and its flags, the recompiler's .h files beside the
 * C, and every file in the other include folders) and of the C file: any header that changes changes every key. One
 * generation is kept: after a build that worked, objects it did not use are removed. The cache sits in the game's
 * folder (files/.../game/objcache/clang), which uninstalling removes. Safe to share between the compiler threads.
 * An app update keeps the folder: whatever it changed (clang, a flag, a header, the C) changes the keys it touches.
 * Beside the objects: context.txt (the last build's context) and last-build.txt (that build's line for the log).
 */
final class ObjCache {
    private final File dir;
    private final Set<String> used = new HashSet<>();
    private int hits;

    /** Part of every context: changing how keys are made changes this (the same as obj_cache.hpp's kSchema). */
    static final String SCHEMA = "ntr-objcache 1";

    ObjCache(File dir) { this.dir = dir; }

    static String hex(byte[] b) {
        final StringBuilder s = new StringBuilder(b.length * 2);
        for (byte x : b) s.append(String.format("%02x", x & 0xff));
        return s.toString();
    }

    private static MessageDigest sha1() {
        try {
            return MessageDigest.getInstance("SHA-1");
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    /** The SHA-1 of a file's bytes, or null when it cannot be read. */
    static String sha1(File f) {
        final MessageDigest md = sha1();
        try (InputStream in = new FileInputStream(f)) {
            final byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0;) md.update(buf, 0, n);
        } catch (IOException e) {
            return null;
        }
        return hex(md.digest());
    }

    static String sha1(String text) { return hex(sha1().digest(text.getBytes(StandardCharsets.UTF_8))); }

    private static void listFiles(File root, String rel, List<String> out) {
        final File[] kids = new File(root, rel).listFiles();
        if (kids == null) return;
        for (File k : kids) {
            final String r = rel.isEmpty() ? k.getName() : rel + "/" + k.getName();
            if (k.isDirectory()) listFiles(root, r, out);
            else if (k.isFile()) out.add(r);
        }
    }

    /** The context every key starts from; null when a folder cannot be read (no cache for that build). */
    static String context(File gen, List<File> includeDirs, String compiler) {
        final StringBuilder text = new StringBuilder(SCHEMA).append("\ncompiler ").append(compiler).append('\n');
        final File[] genFiles = gen.listFiles((d, n) -> !n.endsWith(".c"));
        if (genFiles == null) return null;
        final List<String> headers = new ArrayList<>();
        for (File f : genFiles) if (f.isFile()) headers.add(f.getName());
        Collections.sort(headers);
        for (String h : headers) text.append("gen/").append(h).append(' ').append(sha1(new File(gen, h))).append('\n');
        for (int i = 0; i < includeDirs.size(); i++) {
            if (!includeDirs.get(i).isDirectory()) return null;
            final List<String> files = new ArrayList<>();
            listFiles(includeDirs.get(i), "", files);
            Collections.sort(files);
            for (String f : files)
                text.append("inc").append(i).append('/').append(f).append(' ')
                        .append(sha1(new File(includeDirs.get(i), f))).append('\n');
        }
        return sha1(text.toString());
    }

    /** The key of one C file's object; null with no context or when the file cannot be read. */
    static String key(String context, File source) {
        if (context == null) return null;
        final String src = sha1(source);
        return src == null ? null : sha1(context + " " + src);
    }

    /** Copies the cached object for `key` to `out`; false when there is none (compile it, then store()). */
    boolean fetch(String key, File out) {
        if (key == null) return false;
        final File cached = new File(dir, key + ".o");
        if (!cached.isFile()) return false;
        try {
            Files.copy(cached.toPath(), out.toPath(), StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException e) {
            return false;
        }
        synchronized (this) {
            used.add(key);
            hits++;
        }
        return true;
    }

    /** Keeps a freshly compiled object (through a .part file, so a build cut short leaves no half object behind). */
    void store(String key, File object) {
        if (key == null) return;
        //noinspection ResultOfMethodCallIgnored
        dir.mkdirs();
        final File part = new File(dir, key + ".o.part");
        try {
            Files.copy(object.toPath(), part.toPath(), StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException e) {
            //noinspection ResultOfMethodCallIgnored
            part.delete();
            return;
        }
        if (!part.renameTo(new File(dir, key + ".o"))) {
            //noinspection ResultOfMethodCallIgnored
            part.delete();
            return;
        }
        synchronized (this) {
            used.add(key);
        }
    }

    /** After a build that worked: removes every object this build did not use (one generation is kept). */
    synchronized void keepOnlyUsed() {
        final File[] all = dir.listFiles();
        if (all == null) return;
        for (File f : all) {
            final String n = f.getName();
            if (n.equals("context.txt") || n.equals("last-build.txt")) continue;
            if (!(n.endsWith(".o") && used.contains(n.substring(0, n.length() - 2)))) GameBuilder.deleteTree(f);
        }
    }

    /** Removes every object (a link that failed with cached objects: compile everything again). Hits start over. */
    synchronized void clear() {
        GameBuilder.deleteTree(dir);
        used.clear();
        hits = 0;
    }

    /**
     * After a build that worked: keepOnlyUsed(), then the build's line for the log, also kept in last-build.txt.
     * The same wording as obj_cache.hpp's finish().
     */
    synchronized String finish(String context, String compiler, int objects, double seconds) {
        keepOnlyUsed();
        String before = "";
        try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(new File(dir, "context.txt")))) {
            final String l = r.readLine();
            if (l != null) before = l;
        } catch (IOException ignored) {
            // (no earlier build)
        }
        final String why;
        if (before.isEmpty()) why = "nothing was cached yet (a first build, or the cache was cleared)";
        else if (!before.equals(context))
            why = "the compiler, its flags or the game's headers changed since the last build (an app update), so "
                    + "nothing could be reused";
        else if (hits == objects) why = "nothing changed since the last build";
        else why = (objects - hits) + (objects - hits == 1 ? " C file" : " C files") + " changed since the last build";
        final String line = compiler + ": " + hits + " of " + objects + " objects reused from the cache, compiled and linked in "
                + String.format(java.util.Locale.US, "%.1f", seconds) + " s: " + why;
        //noinspection ResultOfMethodCallIgnored
        dir.mkdirs();
        write(new File(dir, "context.txt"), context + "\n");
        write(new File(dir, "last-build.txt"), line + "\n");
        return line;
    }

    private static void write(File f, String text) {
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) {
            // (only the log line is lost)
        }
    }

    synchronized int hits() { return hits; }
}
