package com.ntrrecomp.engine;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.io.File;
import java.util.HashMap;
import java.util.Map;

/** The games' pictures from the player's own ROM: a story painting and the logo of each game (launcher_art.hpp, in
 *  libntrmusic.so, the same as on the PC). Enlarged once on a quiet thread, never while a game runs or the launcher is
 *  away, and kept in the game's own folder. Without them, or if anything fails, the
 *  plain picture stays (plain(), drawn in code). */
final class LauncherArt {
    /** Where the native side puts the pictures. */
    interface Sink { void show(int[] painting, int w, int h, int[] logo, int logoW, int logoH, boolean fine); }

    /** A game's pictures: the plainly enlarged ones at once (none if the fine ones were kept), then the fine ones. */
    static final class Shown {
        Bitmap plain, plainLogo, fine, fineLogo;
        float focusX, focusY, zoom;
        boolean logoTop;
        long since, fineSince;  // uptime, for the fades
    }

    private static final class Want {
        String game, rom, dir, key;
        int turn;
    }

    // Two threads, a little behind the launcher itself: a painting and its logo in about 8 s (Pixel 8) or 11 s (S10+).
    // Android's "background" priority would keep them on the slowest cores, several times as long.
    static final String FOLDER = "launcher_art";  // (launcher_art.hpp's kFolder)
    private static final int THREADS = 2, NICE = 4;
    private static long job;  // the newest one; the native side gives up on any other

    private final Context context;
    private final GameRegistry registry;
    private final Runnable changed;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Map<String, Shown> shown = new HashMap<>();
    private final Map<String, Integer> turns = new HashMap<>();
    private final Map<String, String> keys = new HashMap<>();
    private Thread thread;
    private String running = "", done = "";

    /** opened: the launcher was opened (not turned or restored), so each game's next painting has its turn. */
    LauncherArt(Context context, GameRegistry registry, boolean opened, Runnable changed) {
        this.context = context;
        this.registry = registry;
        this.changed = changed;
        if (!LauncherMusic.available()) return;
        final SharedPreferences p = prefs();
        for (GameConfig g : registry.games()) {
            final String key = "art_turn_" + g.gameId;
            final int last = p.getInt(key, -1), count = nativeCount(g.gameId);
            final boolean next = (opened || last < 0) && new File(GameRegistry.filesDir(context, g), g.romRelPath).isFile();
            final int turn = next || last < 0 || last >= count ? nativeNextTurn(g.gameId, last) : last;
            turns.put(g.gameId, turn);
            if (next && count > 1) p.edit().putInt(key, turn).apply();
        }
    }

    private SharedPreferences prefs() { return context.getSharedPreferences(NtrLauncherActivity.SUITE_PREFS, Context.MODE_PRIVATE); }

    Shown shown(String gameId) { return shown.get(gameId); }

    /** What the launcher shows now, in either layout, the chosen game first. The same again does nothing. */
    void ensure(GameConfig chosen) {
        if (!LauncherMusic.available()) return;
        final java.util.List<Want> wants = new java.util.ArrayList<>();
        final StringBuilder all = new StringBuilder();
        for (GameConfig g : registry.games()) {
            final File dir = GameRegistry.filesDir(context, g), rom = new File(dir, g.romRelPath);
            final Want w = new Want();
            w.game = g.gameId; w.rom = rom.getAbsolutePath(); w.dir = dir.getAbsolutePath();
            final Integer turn = turns.get(g.gameId);
            w.turn = turn == null ? -1 : turn;
            final boolean on = w.turn >= 0 && rom.isFile() && !new File(dir, LauncherLook.BG_FILE).isFile();
            w.key = on ? LauncherUx.fileStamp(w.rom, rom.lastModified(), rom.length()) + "|" + w.turn : "";
            if (!w.key.equals(keys.get(g.gameId))) shown.remove(g.gameId);
            keys.put(g.gameId, w.key);
            all.append(w.key).append('\n');
            if (on) wants.add(g == chosen ? 0 : wants.size(), w);
        }
        final String key = all.toString();
        if (key.equals(done) || (key.equals(running) && thread != null)) return;
        stop(false);
        if (wants.isEmpty()) { done = key; return; }
        running = key;
        final long mine = ++job;
        nativeAllow(mine);
        final Thread before = thread0;
        thread = thread0 = new Thread(() -> {
            try { if (before != null) before.join(); } catch (InterruptedException e) { return; }
            try {
                for (Want w : wants) make(mine, w, 1, true);
                for (Want w : wants) make(mine, w, nativeCount(w.game), false);  // the paintings of the next openings
            } catch (RuntimeException | OutOfMemoryError e) {
                android.util.Log.w("launcher", "art: " + e);
            }
            main.post(() -> {
                if (mine != job) return;
                done = running; running = ""; thread = null;
            });
        }, "launcher-art");
        thread.start();
    }
    private static Thread thread0;  // the last one started, perhaps still giving up

    private void make(long mine, Want w, int count, boolean show) {
        final float[] place = nativePlace(w.game, w.turn);
        if (place == null) return;
        final long t0 = SystemClock.elapsedRealtime();
        final Sink sink = !show ? null : (painting, pw, ph, logo, lw, lh, fine) -> {
            final Bitmap p = Bitmap.createBitmap(painting, pw, ph, Bitmap.Config.ARGB_8888);
            final Bitmap l = Bitmap.createBitmap(logo, lw, lh, Bitmap.Config.ARGB_8888);
            main.post(() -> {
                if (mine != job || !w.key.equals(keys.get(w.game))) return;
                Shown s = shown.get(w.game);
                if (s == null) {
                    s = new Shown();
                    s.since = SystemClock.uptimeMillis();
                    shown.put(w.game, s);
                }
                s.focusX = place[0]; s.focusY = place[1]; s.zoom = place[2]; s.logoTop = place[3] > 0;
                if (!fine) { s.plain = p; s.plainLogo = l; }
                else if (s.fine == null) {
                    s.fine = p; s.fineLogo = l;
                    s.fineSince = s.plain == null ? 0 : SystemClock.uptimeMillis();
                }
                changed.run();
            });
        };
        final boolean ok = nativeMake(mine, w.game, w.rom, w.dir, w.turn, count, THREADS, NICE, sink);
        android.util.Log.i("launcher", "art: " + w.game + (show ? " shown" : " all") + (ok ? " ready" : " not made")
                + " in " + (SystemClock.elapsedRealtime() - t0) + " ms");
    }

    /** Give up (what is shown stays); ensure() goes on later. wait: until it is no longer writing. */
    void stop(boolean wait) {
        if (!LauncherMusic.available()) return;
        nativeAllow(++job);
        thread = null;
        running = "";
        if (wait && thread0 != null)
            try { thread0.join(1000); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
    }

    private static final Map<String, Bitmap> plain = new HashMap<>();
    /** Our own plain picture of a game, or its name (launcher_plain.hpp): nothing of the game's. Null without the library. */
    static Bitmap plain(String gameId, boolean name) {
        final String key = gameId + name;
        Bitmap b = plain.get(key);
        if (b == null && LauncherMusic.available()) {
            final int[] size = new int[2], px = nativePlain(gameId, name, size);
            if (px != null && size[0] > 0) {
                b = Bitmap.createBitmap(px, size[0], size[1], Bitmap.Config.ARGB_8888);
                plain.put(key, b);
            }
        }
        return b;
    }

    private static native int[] nativePlain(String game, boolean name, int[] size);
    private static native void nativeAllow(long job);
    private static native int nativeCount(String game);
    private static native int nativeNextTurn(String game, int last);
    private static native float[] nativePlace(String game, int turn);
    private static native boolean nativeMake(long job, String game, String rom, String dir, int first, int count, int threads,
                                             int nice, Sink sink);
}
