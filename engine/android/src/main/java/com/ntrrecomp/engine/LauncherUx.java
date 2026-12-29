package com.ntrrecomp.engine;

/** Pure launcher-UX decisions shared in spirit with the picker/PC launchers: same keys and
 *  defaults, native Android rendering. No game data: the continue picture is the player's own
 *  resume picture read in place, the music is made on the phone from the player's own ROM, and
 *  the scenes and intro mark are original shape-drawn art. Everything here is unit-tested
 *  without Android. */
final class LauncherUx {
    static final String PREFS = "suite_prefs";
    // Retired: the intro plays every time the launcher opens, so splash_seen is never read or
    // written any more. The name stays only so the retirement is documented where keys live.
    static final String KEY_SPLASH_SEEN_RETIRED = "splash_seen";
    static final String KEY_SPLASH_FADE = "splash_fade";          // reduced motion: fade only
    static final String KEY_CONTINUE_PICTURE = "continue_picture"; // legacy shared key, fallback only
    static final String KEY_LAUNCHER_SOUNDS = "launcher_sounds";   // 0 off (default), 1 on; 2 is legacy on, never written
    static final String KEY_LAUNCH_SOUND = "launch_sound";         // the Play, Start and Resume jingle, puzzle by default
    static final int LAUNCH_PUZZLE = 0, LAUNCH_ITEM = 1, LAUNCH_SMALL_ITEM = 2,
            LAUNCH_HEART = 3, LAUNCH_GEM = 4, LAUNCH_OFF = 5;
    static final String KEY_VOLUME = "volume";                     // 0..10, default 8
    static final int DEFAULT_VOLUME = 8;
    static final String KEY_LAYOUT = "launcher_layout"; // 0 original, 1 side by side
    static final long PICTURE_MAX_SKEW_MS = 10L * 60L * 1000L;

    // Round-2 intro, generic (Android) ending: identical beats to the PC/picker composition to
    // 1.62 s, a longer settled dwell to 2.70 s, then a crossfade in place to the
    // already-composed Android home (no seam clone), control at 3.00, matching Windows.
    // Reduced motion: settled composition in over 300 ms, hold, out 1.40-1.70.
    static final double SPLASH_SECONDS = 3.00;
    static final double SPLASH_REDUCED_SECONDS = 1.70;
    static final double SPLASH_SKIP_FADE = 0.15;

    private LauncherUx() {}

    // ---- Game status --------------------------------------------------------------------------

    static final int STATUS_ROM_REQUIRED = 0, STATUS_NEEDS_BUILD = 1,
            STATUS_NEEDS_UPDATE = 2, STATUS_READY = 3;

    /** What a game needs before it can play. A built game from an older app install is not
     *  Ready: selecting it rebuilds it first (GameBuilder.moduleStale), so the status says
     *  Needs update up front. Stale only counts with a module there to be stale. */
    static int gameStatus(boolean hasRom, boolean hasModule, boolean moduleStale) {
        if (!hasRom) return STATUS_ROM_REQUIRED;
        if (!hasModule) return STATUS_NEEDS_BUILD;
        return moduleStale ? STATUS_NEEDS_UPDATE : STATUS_READY;
    }

    static String gameStatusLabel(int status) {
        switch (status) {
            case STATUS_READY: return "Ready";
            case STATUS_NEEDS_UPDATE: return "Needs update";
            case STATUS_NEEDS_BUILD: return "Needs build";
            default: return "ROM required";
        }
    }

    static String musicKey(String game) { return "music_" + game; }
    static String continuePictureKey(String game) { return "continue_picture_" + game; }

    /** Every time the launcher opens (a fresh onCreate), plus Replay; never in front of a
     *  benchmark or a continue relaunch, and never on rotation/restore or return from a game
     *  (those are not a fresh open). The legacy splash_seen key plays no part. */
    static boolean shouldShowSplash(boolean freshOpen, boolean bench, boolean relaunch, boolean replay) {
        if (bench || relaunch) return false;
        return replay || freshOpen;
    }

    static double splashDuration(boolean reduced) { return reduced ? SPLASH_REDUCED_SECONDS : SPLASH_SECONDS; }

    static double clamp01(double x) { return Math.max(0, Math.min(1, x)); }
    static double seg(double t, double a, double b) { return clamp01((t - a) / (b - a)); }
    static double smooth(double x) { x = clamp01(x); return x * x * (3 - 2 * x); }
    static double outCubic(double x) { x = clamp01(x); return 1 - (1 - x) * (1 - x) * (1 - x); }
    /** Cosine ease-in-out: the turn starts gently, moves through the middle, and lands softly.
     *  (The old ease-out snapped away at once and then crawled, which is what looked poor.) */
    static double inOut(double x) { return .5 - .5 * Math.cos(Math.PI * clamp01(x)); }
    static double lerp(double a, double b, double x) { return a + (b - a) * x; }

    /** One frame of the intro, all in normalized units (offsets are fractions of the mark). */
    static final class SplashState {
        double markAlpha, markOffsetY, markScale, angleDeg, settle, bloom;
        double railsP, railsAlpha, titleAlpha, titleRise, ruleP, midnightAlpha, starsAlpha;
    }

    static SplashState splashState(double t, boolean reduced) {
        if (reduced) {
            final SplashState s = splashState(1.60, false);  // the settled composition, no turn at all
            final double in = smooth(seg(t, 0, .30)), out = smooth(seg(t, 1.40, 1.70));
            s.midnightAlpha = 1 - out;
            s.markAlpha *= in * (1 - out);
            s.railsAlpha *= in * (1 - out);
            s.titleAlpha *= in * (1 - out);
            s.starsAlpha *= in * (1 - out);
            s.bloom = 0;
            s.markOffsetY = 0;
            s.titleRise = 0;
            return s;
        }
        final SplashState s = new SplashState();
        final double turnSeg = seg(t, .38, 1.08);
        final double turn = inOut(turnSeg);
        // One real 180 degree turn, then a small damped overshoot past upright and back.
        s.angleDeg = 180 * (1 - turn)
                - (t > 1.08 ? 5 * Math.sin(seg(t, 1.08, 1.38) * Math.PI) : 0);
        s.settle = smooth(seg(t, 1.02, 1.28));
        s.markScale = lerp(.78, 1.0, outCubic(seg(t, 0, .45)))
                * (1 + .035 * Math.sin(Math.PI * turnSeg));
        // Rises in, lifts a little halfway through the turn, lands where it rests.
        s.markOffsetY = lerp(.16, 0, outCubic(seg(t, 0, .45))) - .09 * Math.sin(Math.PI * turnSeg);
        final double out = smooth(seg(t, 2.70, 3.00));  // generic crossfade to the Android home
        s.markAlpha = smooth(seg(t, 0, .28)) * (1 - out);
        s.bloom = t > 1.02 ? .75 * Math.sin(Math.PI * seg(t, 1.02, 1.65)) : 0;
        s.railsP = seg(t, .95, 1.45);
        s.railsAlpha = 1 - out;
        s.titleAlpha = smooth(seg(t, 1.18, 1.48)) * (1 - out);
        s.titleRise = .07 * (1 - outCubic(seg(t, 1.18, 1.48)));
        s.ruleP = smooth(seg(t, 1.30, 1.62));
        s.midnightAlpha = 1 - out;
        s.starsAlpha = smooth(seg(t, 0, .35)) * (1 - out);
        return s;
    }

    /** Skip gate: a press held from launch can never skip the intro unseen. Input counts only
     *  once everything has been seen released, and only a fresh press (not a repeat) skips.
     *  A skip freezes the composition and fades it out over 150 ms; a late skip never extends
     *  the intro past its normal end. */
    static final class SkipGate {
        private boolean released;
        private double skipAt = -1;
        void noteReleased() { released = true; }
        boolean released() { return released; }
        boolean press(double t, boolean fresh) {
            if (!released || !fresh || skipAt >= 0) return false;
            skipAt = t;
            return true;
        }
        boolean skipping() { return skipAt >= 0; }
        double shownT(double t) { return skipAt >= 0 ? skipAt : t; }
        double end(double duration) {
            return skipAt >= 0 ? Math.min(duration, skipAt + SPLASH_SKIP_FADE) : duration;
        }
        double alpha(double t) {
            return skipAt >= 0 ? 1 - smooth(seg(t, skipAt, skipAt + SPLASH_SKIP_FADE)) : 1;
        }
    }

    // ---- Continue picture -------------------------------------------------------------------

    /** A continue picture is only trusted with its resume state, written at about the same time. */
    static boolean pictureTimely(boolean enabled, boolean hasState, long stateMtime, long pictureMtime) {
        return enabled && hasState && stateMtime > 0 && pictureMtime > 0
                && Math.abs(stateMtime - pictureMtime) <= PICTURE_MAX_SKEW_MS;
    }

    /** Which continue picture: 0 none, 1 resume_bottom.png, 2 resume.png. A missing file is a
     *  mtime of 0 or less. Only pictures written with this resume state count, and of those the
     *  newest wins (a tie keeps the dedicated bottom capture), so a stale bottom file can never
     *  shadow a fresh resume.png -- the PC fix, same rule. */
    static int chooseContinuePicture(long stateMtime, long bottomMtime, long bothMtime) {
        final boolean bottom = pictureTimely(true, stateMtime > 0, stateMtime, bottomMtime);
        final boolean both = pictureTimely(true, stateMtime > 0, stateMtime, bothMtime);
        if (bottom && both) return bothMtime > bottomMtime ? 2 : 1;
        return bottom ? 1 : both ? 2 : 0;
    }

    /** A cached picture is keyed by path AND mtime AND size, never by path alone: the games
     *  rewrite the same resume path every quit, so a path-only key shows the pre-game picture
     *  forever (proven on PC). A missing file stamps as path|0|0. */
    static String fileStamp(String path, long mtime, long size) {
        return path + "|" + mtime + "|" + size;
    }

    /** Top of the bottom DS screen in a both-screens picture (0 for a bottom-only picture). */
    static int bottomTop(int width, int height, boolean bottomOnly) {
        if (bottomOnly || width <= 0 || height <= 0) return 0;
        return height > width ? height / 2 : 0;
    }

    /** Blank / near-uniform (a fade frame) check over sampled ARGB pixels. */
    static boolean blankish(int[] pixels) {
        if (pixels == null || pixels.length == 0) return true;
        int lo = 255, hi = 0;
        for (int p : pixels) {
            final int lum = (((p >> 16) & 0xFF) * 3 + ((p >> 8) & 0xFF) * 6 + (p & 0xFF)) / 10;
            lo = Math.min(lo, lum);
            hi = Math.max(hi, lum);
        }
        return hi - lo < 12;
    }

    /** The largest size of the image's own aspect inside a box: contain, never cover, so scene
     *  art and the continue picture are shown whole at any window shape. Returns {w, h}. */
    static int[] contain(int iw, int ih, int boxW, int boxH) {
        if (iw <= 0 || ih <= 0 || boxW <= 0 || boxH <= 0) return new int[] {Math.max(0, boxW), Math.max(0, boxH)};
        final double s = Math.min((double) boxW / iw, (double) boxH / ih);
        return new int[] {Math.max(1, (int) Math.round(iw * s)), Math.max(1, (int) Math.round(ih * s))};
    }

    // ---- Launcher music ---------------------------------------------------------------------

    static int clampVolume(int v) { return Math.max(0, Math.min(10, v)); }
    static int clampSounds(int v) { return Math.max(0, Math.min(2, v)); }
    /** An unknown launch sound is the puzzle, never a surprise silence (the PC rule). */
    static int clampLaunchSound(int v) { return v >= 0 && v <= LAUNCH_OFF ? v : LAUNCH_PUZZLE; }
    /** The one Launch sound row over the two stored keys, with no surprise migration:
     *  sounds off (or missing, which callers read as 0) is Off whatever choice is stored;
     *  sounds on keeps the stored choice, and the legacy sounds=2 is simply on, so a
     *  missing choice (read as the puzzle) stays the puzzle. Writing the row writes both
     *  keys: a sound is sounds=1 plus that choice, Off is sounds=0 plus LAUNCH_OFF. */
    static int launchRowChoice(int sounds, int choice) {
        return clampSounds(sounds) == 0 ? LAUNCH_OFF : clampLaunchSound(choice);
    }
    static int clampLayout(int v) { return v == 1 ? 1 : 0; }
    static boolean focusLayout(int layout, boolean suite, int games) { return clampLayout(layout) == 1 && suite && games == 2; }

    // ---- Side-by-side picker, the two-game picker -------------------------------------------------
    // picker home, 1280x720: the chosen game is 770 px at the seam's mid height, the other
    // 510, the seam slants 0.16 px right per px up, and the side moves linearly in 0.28 s
    // with smoothstep applied at draw. Landscape keeps those exact proportions. Portrait has
    // far less width to share, so the chosen game takes 74 percent and the other is a dimmed
    // sliver you can still tap; the slant softens so the sliver never pinches shut.
    static final long PICKER_MS = 280;
    static double pickerRaw(double from, double to, long elapsedMs, boolean reduced) {
        if (reduced || elapsedMs >= PICKER_MS) return to;
        if (elapsedMs <= 0) return from;
        return lerp(from, to, elapsedMs / (double) PICKER_MS);
    }
    static double pickerSeamFraction(double raw, boolean landscape) {
        final double chosen = landscape ? 770.0 / 1280.0 : .74;
        return lerp(chosen, 1 - chosen, smooth(raw));
    }
    /** Seam x as a fraction of width at a height fraction (0 top, 1 bottom). */
    static double pickerSeamAt(double raw, boolean landscape, double yFrac, double aspect) {
        final double slant = (landscape ? .16 : .07) / Math.max(.2, aspect);
        return pickerSeamFraction(raw, landscape) + (.5 - clamp01(yFrac)) * slant;
    }
    static double pickerOn(double raw, int index) { return clamp01(1 - Math.abs(smooth(raw) - index)); }
    static int pickerHit(double xFrac, double seamFrac) { return xFrac < seamFrac ? 0 : 1; }
    /** picker light: scene chosen 1.00, other 0.42; a continue picture sits darker under
     *  the titles, 0.52 chosen and 0.30 other. */
    static double pickerLight(double on, boolean continuePicture) {
        return continuePicture ? .30 + .22 * clamp01(on) : .42 + .58 * clamp01(on);
    }

    /** The chosen jingle on a user Play, Start or Resume only: the derived Launch sound
     *  row is not Off, a ROM to make it from, and never in front of a benchmark or continue
     *  relaunch. No stored choice is the puzzle, as it always was. */
    static boolean launchJingleWanted(int sounds, int choice, boolean hasRom, boolean straightToGame) {
        return launchRowChoice(sounds, choice) != LAUNCH_OFF && hasRom && !straightToGame;
    }

    /** The jingle's real length, capped so a bad render can never ring for ever. The longest
     *  offered sound (the Spirit Tracks gem) rings for under four seconds, so the cap is
     *  headroom, not a cut. Zero for anything unusable, which launches at once. This bounds
     *  the sound, not the launch: the launch only waits launchHeadStartMs of it. */
    static long launchJingleMs(int samples, int rate, int channels) {
        if (samples < 2 || rate <= 0 || channels <= 0) return 0;
        return Math.min(4500L, (samples / (long) channels) * 1000L / rate);
    }

    /** How long a launch actually waits: a short head start so the first notes are heard
     *  with the launcher still in front, then the game starts and the rest of the jingle
     *  rings out over its first moments (the game is a process of its own on both
     *  platforms, so the launcher's audio outlives the handoff). Waiting the whole sound
     *  out was the bug hands-on testing found: Play sat there for seconds. A sound shorter
     *  than the head start is never padded, and nothing unusable waits at all. */
    static long launchHeadStartMs(long jingleMs) {
        return Math.max(0L, Math.min(200L, jingleMs));
    }

    /** 0..10, shown x10%, heard quadratic (the PC/picker gain). */
    static double volumeGain(int volume) {
        final double v = clampVolume(volume);
        return v * v / 100.0;
    }

    /** The options row: 0 Off, 1 Title theme, then Track N of M. Index is a track-list index,
     *  -1 for off; the stored preference keeps the sequence number, resolved natively. */
    static String musicLabel(int index, int count) {
        if (index < 0 || count <= 0) return "Off";
        if (index == 0) return "Title theme";
        return "Track " + (Math.min(index, count - 1) + 1) + " of " + count;
    }

    /** Step a music row (0 = Off, 1..count = tracks) with wrap, back to a track index (-1 off). */
    static int stepMusicIndex(int index, int count, int dir) {
        if (count <= 0) return -1;
        final int rows = count + 1;
        final int row = ((index + 1 + dir) % rows + rows) % rows;
        return row - 1;
    }

    /** The same key again is a no-op (a redraw, skip or replay never restarts the music); a
     *  replaced ROM at the same path is a different key, so its track is made again. */
    static String musicWantKey(String game, int index, String romPath, long romMtime, long romSize) {
        return game + "|" + index + "|" + fileStamp(romPath == null ? "" : romPath, romMtime, romSize);
    }

    /** A detached render may only land in the session that asked for it: stopping for a game
     *  launch (or retargeting) bumps the generation, so a late render or jingle can never
     *  resurrect under the game or on the way back. */
    static final class Generation {
        private long generation;
        synchronized long begin() { return generation; }
        synchronized long invalidate() { return ++generation; }
        synchronized boolean accept(long g) { return g == generation; }
    }

    /** The next frame to play: at the end, go back to the track's real loop start, never to the
     *  top unless that is where it loops. A loop start outside the track falls back to 0. */
    static long loopFrame(long at, long frames, long loopStart) {
        if (frames <= 0) return 0;
        if (at >= 0 && at < frames) return at;
        return loopStart >= 0 && loopStart < frames ? loopStart : 0;
    }

    /** One fade step for a chunk of frames: out over 0.25 s, in over 0.60 s, linear in gain. */
    static double fadeStep(double gain, double target, int frames, int rate) {
        if (rate <= 0 || frames <= 0) return gain;
        final double seconds = target > gain ? .60 : .25;
        final double step = frames / (seconds * rate);
        return gain + Math.max(-step, Math.min(step, target - gain));
    }

    // ---- Sound test -------------------------------------------------------------------------

    static String songLabel(int songNumber) { return "Song " + songNumber; }

    static String soundTestFavsKey(String game) { return "sound_test_favs_" + game; }

    static boolean containsTrack(int[] tracks, int songNumber) {
        if (tracks == null) return false;
        for (int t : tracks) if (t == songNumber) return true;
        return false;
    }

    /** Parse comma-separated favourite song numbers, ignoring unknown or non-numeric entries. */
    static int[] parseFavourites(String raw, int[] validTracks) {
        if (raw == null || raw.isEmpty() || validTracks == null || validTracks.length == 0)
            return new int[0];
        final java.util.TreeSet<Integer> out = new java.util.TreeSet<>();
        for (String tok : raw.split(",")) {
            final String s = tok.trim();
            if (s.isEmpty()) continue;
            try {
                final int n = Integer.parseInt(s);
                if (containsTrack(validTracks, n)) out.add(n);
            } catch (NumberFormatException ignored) {}
        }
        final int[] res = new int[out.size()];
        int i = 0;
        for (int n : out) res[i++] = n;
        return res;
    }

    static String formatFavourites(int[] favs) {
        if (favs == null || favs.length == 0) return "";
        final java.util.TreeSet<Integer> sorted = new java.util.TreeSet<>();
        for (int n : favs) sorted.add(n);
        final StringBuilder sb = new StringBuilder();
        boolean first = true;
        for (int n : sorted) {
            if (!first) sb.append(',');
            first = false;
            sb.append(n);
        }
        return sb.toString();
    }

    static boolean isFavourite(int[] favs, int songNumber) {
        return containsTrack(favs, songNumber);
    }

    static int[] toggleFavourite(int[] favs, int songNumber, int[] validTracks) {
        final java.util.TreeSet<Integer> set = new java.util.TreeSet<>();
        if (favs != null) {
            for (int n : favs) if (containsTrack(validTracks, n)) set.add(n);
        }
        if (containsTrack(validTracks, songNumber)) {
            if (!set.remove(songNumber)) set.add(songNumber);
        }
        final int[] res = new int[set.size()];
        int i = 0;
        for (int n : set) res[i++] = n;
        return res;
    }

    /** Map current playback frame to the same time position in the target version. */
    static long seekFrameForSwitch(long fromFrame, int fromRate, long toFrames, int toRate,
                                   long toLoop, boolean loopEnabled) {
        if (toFrames <= 0 || fromRate <= 0 || toRate <= 0) return 0;
        final long target = Math.round((double) Math.max(0L, fromFrame) * toRate / fromRate);
        if (target < toFrames) return target;
        if (!loopEnabled) return toFrames - 1;
        final long loop = (toLoop >= 0 && toLoop < toFrames) ? toLoop : 0;
        final long span = toFrames - loop;
        return span > 0 ? loop + ((target - loop) % span) : 0;
    }
}
