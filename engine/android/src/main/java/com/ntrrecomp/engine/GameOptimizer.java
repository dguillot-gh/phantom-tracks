package com.ntrrecomp.engine;

import android.app.ActivityManager;
import android.content.Context;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;

/**
 * The game build with clang: the C from the recompiler (GameBuilder.run without TinyCC) is compiled with clang -O2 on
 * the phone, several files at a time, and linked with lld into files/game/<moduleLibName> (OptimizeService runs it,
 * with a notification; TinyCC builds it instead when this fails). clang and lld come in the APK's native library
 * folder, the only place Android lets an app run programs from:
 * - libllvm.so: one program holding both ("libllvm.so clang ...", "libllvm.so ld.lld ...";
 *   scripts/build.py device-llvm), or
 * - libclang_exe.so + liblld_exe.so plus their shared libraries (a prebuilt clang, e.g. Termux's).
 * Nothing is downloaded. The C stays in files/opt (GameBuilder) until this has run.
 */
final class GameOptimizer {
    private GameOptimizer() {}

    /** -O level: -O2 (clang's -O1 and -O2 run the game about the same, -O2 takes ~20% longer to build). */
    static final String LEVEL = "-O2";

    static File dir(Context c) { return dir(c, GameConfig.of(c)); }

    static File dir(Context c, GameConfig cfg) { return new File(GameRegistry.filesDir(c, cfg), "opt"); }

    private static File lib(Context c, String name) { return new File(c.getApplicationInfo().nativeLibraryDir, name); }

    static boolean available(Context c) {
        return lib(c, "libllvm.so").isFile() || (lib(c, "libclang_exe.so").isFile() && lib(c, "liblld_exe.so").isFile());
    }

    /** True when the quick build left C for this (the optimised build has not run, or was cut short). */
    static boolean pending(Context c) { return pending(c, GameConfig.of(c)); }

    static boolean pending(Context c, GameConfig cfg) {
        return available(c) && new File(dir(c, cfg), "gen").isDirectory();
    }

    /** 0-100 while run() works; -1 when idle. */
    static volatile int progress = -1;

    private static List<String> clang(Context c) {
        final File llvm = lib(c, "libllvm.so");
        return llvm.isFile() ? new ArrayList<>(Arrays.asList(llvm.getPath(), "clang"))
                : new ArrayList<>(Arrays.asList(lib(c, "libclang_exe.so").getPath()));
    }

    private static List<String> lld(Context c) {
        final File llvm = lib(c, "libllvm.so");
        return llvm.isFile() ? new ArrayList<>(Arrays.asList(llvm.getPath(), "ld.lld"))
                : new ArrayList<>(Arrays.asList(lib(c, "liblld_exe.so").getPath(), "-flavor", "gnu"));
    }

    /** How many files at once: every core up to 6 (the player waits for this build), memory permitting. */
    static int jobs(Context c) {
        int n = Math.max(1, Math.min(6, Runtime.getRuntime().availableProcessors()));
        final ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        if (am != null) {
            final ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
            am.getMemoryInfo(mi);
            // (~450 MB per compiler at most; Android frees cached apps for it, so count all memory, 1.3 GB per job)
            n = (int) Math.max(1, Math.min(n, mi.totalMem / (1300L << 20)));
        }
        return n;
    }

    static String run(Context c, File module) {
        return run(c, GameConfig.of(c), module);
    }

    /** Builds the optimised module and puts it in place of `module`. Returns null when done, else why not. */
    static String run(Context c, GameConfig cfg, File module) {
        final String tag = cfg.logTagOpt;
        final File opt = dir(c, cfg), gen = new File(opt, "gen"), obj = new File(opt, "obj"), tccObj = new File(opt, "tcc-obj");
        // With a hot list (config/<code>/hot.txt -> hot_*.c), only the hot files and the function table are compiled again;
        // TinyCC's objects of the rest are linked in as they are. Else every file.
        final File[] hot = gen.listFiles((d, n) -> n.startsWith("hot_") && n.endsWith(".c"));
        final boolean mixed = hot != null && hot.length > 0 && tccObj.isDirectory();
        final File[] sources = gen.listFiles((d, n) -> n.endsWith(".c")
                && (!mixed || n.startsWith("hot_") || n.equals("func_table.c")));
        if (sources == null || sources.length == 0) return "No C to optimise (build the game first).";
        GameBuilder.deleteTree(obj);
        //noinspection ResultOfMethodCallIgnored
        obj.mkdirs();
        // Biggest first, so the last files to finish are small ones.
        Arrays.sort(sources, (a, b) -> Long.compare(b.length(), a.length()));
        long total = 0;
        for (File f : sources) total += f.length();
        final long all = total;
        final AtomicLong done = new AtomicLong();
        final AtomicReference<String> error = new AtomicReference<>();
        final int jobs = jobs(c);
        final long start = System.nanoTime();
        progress = 0;
        BugReport.buildLog(c, "optimised build: " + sources.length + " files, " + (all >> 20) + " MB of C, " + jobs + " at once, "
                + LEVEL + (mixed ? " (hot functions only, the rest from TinyCC)" : ""));
        // Objects a build before this one compiled from the same C with the same headers and the same clang are
        // copied, not compiled again (ObjCache). The cache sits beside the module: game/objcache/clang.
        final List<String> flags = Arrays.asList("--target=aarch64-linux-android26", LEVEL, "-fPIC", "-w", "-c",
                "-ffreestanding", "-nostdinc");
        final File clangBin = lib(c, "libllvm.so").isFile() ? lib(c, "libllvm.so") : lib(c, "libclang_exe.so");
        final String clangSha1 = ObjCache.sha1(clangBin);
        final String ctx = clangSha1 == null ? null : ObjCache.context(gen,
                Arrays.asList(new File(opt, "inc"), new File(opt, "rt")),
                "clang " + clangSha1 + " " + String.join(" ", flags) + " -DNTR_GAME_MODULE=1");
        final ObjCache cache = new ObjCache(new File(module.getParentFile(), "objcache/clang"));
        final File tmp = new File(module.getPath() + ".opt");
        long compiled;
        for (int attempt = 0; ; attempt++) {
            final ExecutorService pool = Executors.newFixedThreadPool(jobs);
            for (File src : sources) {
                pool.execute(() -> {
                    if (error.get() != null) return;
                    final String name = src.getName().replace(".c", "");
                    final File o = new File(obj, name + ".o"), objTmp = new File(obj, name + ".o.tmp");
                    final String key = ObjCache.key(ctx, src);
                    if (cache.fetch(key, o)) {
                        progress = (int) (95 * done.addAndGet(src.length()) / all);
                        return;
                    }
                    final List<String> cmd = clang(c);
                    cmd.addAll(flags);
                    cmd.addAll(Arrays.asList("-isystem", new File(opt, "inc").getPath(),
                            "-I" + gen.getPath(), "-I" + new File(opt, "rt").getPath(), "-DNTR_GAME_MODULE=1",
                            src.getPath(), "-o", objTmp.getPath()));
                    final long t0 = System.nanoTime();
                    final String err = exec(c, cmd);
                    if (err != null || !objTmp.renameTo(o)) {
                        error.compareAndSet(null, "Compiling " + src.getName() + " failed: " + err);
                        return;
                    }
                    cache.store(key, o);
                    Log.i(tag, src.getName() + " " + ((System.nanoTime() - t0) / 1000000) + " ms");
                    progress = (int) (95 * done.addAndGet(src.length()) / all);
                });
            }
            pool.shutdown();
            try {
                while (!pool.awaitTermination(1, TimeUnit.SECONDS)) { /* wait */ }
            } catch (InterruptedException e) {
                pool.shutdownNow();
                progress = -1;
                return "Stopped.";
            }
            if (error.get() != null) {
                progress = -1;
                return error.get();
            }
            compiled = System.nanoTime();
            // --threads=1: lld's parallel link can crash on Android (FF7-recomp-android saw it now and then).

            final List<String> link = lld(c);
            // -Bsymbolic: calls and pointers between the game's functions bind inside the module (TinyCC's objects need it).
            link.addAll(Arrays.asList("--threads=1", "-shared", "-Bsymbolic", "-soname", cfg.moduleLibName, "-o", tmp.getPath()));
            final File[] objects = obj.listFiles((d, n) -> n.endsWith(".o"));
            if (objects == null) return "No objects.";
            Arrays.sort(objects);
            for (File o : objects) link.add(o.getPath());
            if (mixed) {
                final File[] rest = tccObj.listFiles((d, n) -> n.endsWith(".o") && !new File(obj, n).isFile());
                if (rest == null) return "No TinyCC objects.";
                Arrays.sort(rest);
                for (File o : rest) link.add(o.getPath());
            }
            // Match the ARM64 TinyCC link on Android's x86-64 native bridge.
            final File guestLibc = new File("/system/lib64/arm64/libc.so");
            link.add(guestLibc.isFile() ? guestLibc.getPath() : "/system/lib64/libc.so");
            final String err = exec(c, link);
            if (err != null && attempt == 0 && cache.hits() > 0) {
                // A cached object should never break the link, but a damaged cache must not stop the build: drop it
                // and compile everything again.
                BugReport.buildLog(c, "optimised build: the link failed with " + cache.hits()
                        + " cached objects, compiling them all again");
                cache.clear();
                done.set(0);
                GameBuilder.deleteTree(obj);
                //noinspection ResultOfMethodCallIgnored
                obj.mkdirs();
                continue;
            }
            if (err != null) {
                progress = -1;
                return "Linking the optimised game failed: " + err;
            }
            break;
        }
        if (!tmp.renameTo(module)) {
            progress = -1;
            return "Cannot store the optimised game.";
        }
        final long end = System.nanoTime();
        final String cacheLine = ctx == null ? null : cache.finish(ctx, "clang", sources.length, (end - start) / 1e9);
        final String line = "clang " + LEVEL + (mixed ? " hot functions" : "") + ", " + jobs + " at once: compile " + ((compiled - start) / 1000000000)
                + " s (" + cache.hits() + " of " + sources.length + " from the cache), link " + ((end - compiled) / 1000000) + " ms, " + (module.length() >> 20) + " MB";
        BugReport.buildLog(c, "optimised build done: " + line);
        if (cacheLine != null) BugReport.buildLog(c, cacheLine);
        try (FileOutputStream out = new FileOutputStream(new File(module.getParentFile(), "optimised.txt"))) {
            out.write((cacheLine == null ? line : line + "\n" + cacheLine).getBytes("UTF-8"));
        } catch (IOException ignored) {
            // (only shown in the Game ROM dialog)
        }
        GameBuilder.deleteTree(opt);
        progress = -1;
        return null;
    }

    /** Runs a tool from the native library folder; returns null when it exits 0, else its last output. */
    private static String exec(Context c, List<String> cmd) {
        try {
            final ProcessBuilder pb = new ProcessBuilder(cmd).redirectErrorStream(true);
            // (a prebuilt clang's shared libraries sit beside it)
            pb.environment().put("LD_LIBRARY_PATH", c.getApplicationInfo().nativeLibraryDir);
            final Process p = pb.start();
            final StringBuilder out = new StringBuilder();
            try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream()))) {
                String l;
                while ((l = r.readLine()) != null) if (out.length() < 4000) out.append(l).append('\n');
            }
            final int rc = p.waitFor();
            return rc == 0 ? null : "exit " + rc + "\n" + out;
        } catch (IOException | InterruptedException e) {
            return e.toString();
        }
    }
}
