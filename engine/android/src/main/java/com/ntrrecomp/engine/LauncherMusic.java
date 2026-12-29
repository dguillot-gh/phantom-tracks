package com.ntrrecomp.engine;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Build;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.util.HashMap;
import java.util.Map;

/** The launcher's music on Android, mirroring the PC behaviour (pc_launcher_music.cpp) without
 *  SDL: a per-game track made in a background thread from the player's own ROM by the shared
 *  platform-free renderer (title_music.cpp, in the tiny libntrmusic.so) and cached as a WAV in
 *  private player data, exact-tag reuse, a 300 ms settle so scrolling tracks abandons the ones
 *  passed, a generation gate so a late render can never resurrect under a game, the old track
 *  out over 0.25 s and the new in over 0.60 s, quadratic volume, and silence on any failure.
 *  Playback is one AudioTrack in stream mode fed by a writer thread reading the cache in place
 *  and looping at the track's real loop start (MediaPlayer cannot do that, so it is not used).
 *  Short sounds are rendered in memory only and never written down. The player's own WAVs are
 *  not offered on Android yet: the cache lives in the app's private folder, which is no place
 *  to ask anyone to put files. If the native library is missing, everything here is silence
 *  and the options rows are not shown at all -- no dead toggles. */
final class LauncherMusic {
    enum Status { None, Making, On, Failed }

    private static final int RATE = 32000, CHANNELS = 2, CHUNK_FRAMES = 1024;

    private static Boolean loaded;

    static synchronized boolean available() {
        if (loaded == null) {
            try {
                System.loadLibrary("ntrmusic");
                loaded = true;
            } catch (UnsatisfiedLinkError | SecurityException e) {
                loaded = false;
            }
        }
        return loaded;
    }

    private static native int nativeTrackCount(String game);
    private static native int nativeTrackIndex(String game, String pref);
    private static native String nativeChoiceForIndex(String game, int index);
    private static native void nativeBegin(long generation);
    private static native int[] nativeTrackNumbers(String game);
    private static native long[] nativeEnsureTrack(String game, int index, String romPath,
                                                   String cachePath, long generation);
    private static native short[] nativeLaunchShot(String game, String romPath, int choice);
    private static native void nativeSoundTestBegin(long generation);
    private static native boolean nativeEnhancedReady(String romPath, String madeMusicDir, int songNumber);
    private static native long[] nativeSoundTestOriginal(String romPath, int songNumber, String homeCachePath,
                                                         String outWavPath, long generation);
    private static native long[] nativeSoundTestEnhanced(String romPath, String madeMusicDir, int songNumber,
                                                         String outWavPath, long generation);

    static final class SoundTestStatus {
        boolean active;
        boolean playing;
        boolean wantEnhanced;
        boolean actualEnhanced;
        boolean makingEnhanced;
        boolean enhancedFailed;
        String note = "";
    }

    int trackCount(String game) { return available() ? nativeTrackCount(game) : 0; }
    int[] trackNumbers(String game) {
        if (!available()) return new int[0];
        final int[] nums = nativeTrackNumbers(game);
        return nums != null ? nums : new int[0];
    }
    boolean enhancedReady(File rom, File madeMusicDir, int songNumber) {
        if (!available() || rom == null || !rom.isFile() || madeMusicDir == null || songNumber < 0)
            return false;
        return nativeEnhancedReady(rom.getAbsolutePath(), madeMusicDir.getAbsolutePath(), songNumber);
    }
    int trackIndex(String game, String pref) {
        return available() ? nativeTrackIndex(game, pref == null ? "" : pref) : -1;
    }
    String choiceForIndex(String game, int index) {
        return available() ? nativeChoiceForIndex(game, index) : "off";
    }

    private final Context context;
    private final Runnable onStatusChanged;
    private final LauncherUx.Generation gate = new LauncherUx.Generation();
    private final LauncherUx.Generation stGate = new LauncherUx.Generation();
    private final Object lock = new Object();
    private final Map<String, short[]> shotCache = new HashMap<>();

    private volatile Status status = Status.None;
    private String key = "";
    private double volume = LauncherUx.volumeGain(LauncherUx.DEFAULT_VOLUME);
    private double gain, target;
    private RandomAccessFile source;
    private long dataOffset, frames, loopStart, at;
    private boolean loopEnabled = true;
    private boolean stActive, stPlaying, stWantEnhanced, stActualEnhanced, stMakingEnhanced, stEnhancedFailed;
    private String stNote = "";
    private File stRom, stMadeDir;
    private int stSongNumber = -1;
    private long stCurrentGen = 0;
    private File stOrigFile, stEnhFile;
    private long stOrigData, stOrigFrames, stOrigLoop;
    private long stEnhData, stEnhFrames, stEnhLoop;
    private short[] shot;
    private int shotAt;
    private double shotGain = 1;
    private AudioTrack track;
    private Thread writer;
    private volatile boolean writerRunning;
    private volatile boolean launchHandoff;  // a jingle is ringing out over a game start
    private long handoffGeneration = -1;     // which handoff that is, under the lock
    private volatile boolean focusHeld = true;
    private AudioFocusRequest focusRequest;

    LauncherMusic(Context c, Runnable onStatusChanged) {
        this.context = c.getApplicationContext();
        this.onStatusChanged = onStatusChanged;
    }

    Status status() { return status; }

    /** True while a launch jingle is ringing out over the game it launched: the launcher
     *  pausing for that game must not silence it. The jingle thread stops it itself. */
    boolean launchHandoff() { return launchHandoff; }

    private void setStatus(Status s) {
        if (status == s) return;
        status = s;
        if (onStatusChanged != null) onStatusChanged.run();
    }

    void setVolume(int volume10) {
        synchronized (lock) { volume = LauncherUx.volumeGain(volume10); }
    }

    /** Idempotent owner, called at the end of every refresh: the same want again is a no-op, so
     *  a redraw, an intro skip or a replay never restarts the music. */
    void ensure(String game, String pref, File rom, int volume10) {
        setVolume(volume10);
        if (!available()) { setStatus(Status.None); return; }
        final int index = trackIndex(game, pref);
        final boolean hasRom = rom != null && rom.isFile();
        final String want = LauncherUx.musicWantKey(game, index,
                hasRom ? rom.getAbsolutePath() : "", hasRom ? rom.lastModified() : 0,
                hasRom ? rom.length() : 0);
        final long generation;
        synchronized (lock) {
            if (want.equals(key)) return;
            key = want;
            target = 0;                       // the old one fades out over 0.25 s
            generation = gate.invalidate();   // and any render still out is abandoned
        }
        nativeBegin(generation);
        if (index < 0 || !hasRom) { setStatus(Status.None); return; }
        setStatus(Status.Making);
        startWriter();
        final File cache = new File(new File(context.getFilesDir(), "music"), game + ".wav");
        final Thread t = new Thread(() -> load(game, index, rom, cache, generation), "launcher-music");
        t.setDaemon(true);
        t.start();
    }

    private void load(String game, int index, File rom, File cache, long generation) {
        try {
            Thread.sleep(300);  // settle: tracks scrolled past are abandoned before any work
        } catch (InterruptedException e) {
            return;
        }
        if (!gate.accept(generation)) return;
        final long[] info;
        try {
            info = nativeEnsureTrack(game, index, rom.getAbsolutePath(), cache.getAbsolutePath(), generation);
        } catch (RuntimeException e) {
            if (gate.accept(generation)) setStatus(Status.Failed);
            return;
        }
        if (!gate.accept(generation)) return;
        // {dataOffset, frames, loopStart, rate, channels}: our own cache is 32 kHz stereo.
        if (info == null || info.length < 5 || info[1] <= 0 || info[3] != RATE || info[4] != CHANNELS) {
            setStatus(Status.Failed);
            return;
        }
        final RandomAccessFile f;
        try {
            f = new RandomAccessFile(cache, "r");
        } catch (IOException e) {
            setStatus(Status.Failed);
            return;
        }
        synchronized (lock) {
            if (!gate.accept(generation)) {
                try { f.close(); } catch (IOException ignored) {}
                return;
            }
            closeSourceLocked();
            source = f;
            dataOffset = info[0];
            frames = info[1];
            loopStart = info[2];
            at = 0;
            gain = 0;
            target = 1;                       // in over 0.60 s
        }
        setStatus(Status.On);
    }

    private short[] launchSamples(String game, int choice, File rom) {
        final int wanted = LauncherUx.clampLaunchSound(choice);
        final String cacheKey = "launch|" + game + "|" + wanted + "|"
                + LauncherUx.fileStamp(rom.getAbsolutePath(), rom.lastModified(), rom.length());
        synchronized (lock) {
            final short[] hit = shotCache.get(cacheKey);
            if (hit != null) return hit;
        }
        short[] samples;
        try {
            samples = nativeLaunchShot(game, rom.getAbsolutePath(), wanted);
        } catch (RuntimeException | LinkageError e) {
            return null;
        }
        if (samples == null || samples.length < 2) return null;
        synchronized (lock) { shotCache.put(cacheKey, samples); }
        return samples;
    }

    /** Make the chosen jingle ahead of time (in memory only) so Play does not wait on a render. */
    void preloadLaunch(String game, int choice, File rom) {
        if (!available() || rom == null || !rom.isFile()) return;
        final Thread t = new Thread(() -> launchSamples(game, choice, rom), "launcher-jingle-preload");
        t.setDaemon(true);
        t.start();
    }

    /** One launch-jingle line for the log: the choice, its length and the stage only. No
     *  paths and no game data, so a silent launch can be diagnosed from this alone. */
    private static void logJingle(int choice, long ms, String stage) {
        android.util.Log.i("NtrLauncher",
                "launch jingle choice=" + choice + " ms=" + ms + " stage=" + stage);
    }

    private synchronized boolean writerAlive() {
        return writerRunning && writer != null && writer.isAlive();
    }

    /** The chosen jingle on Play, Start or Resume, from that game's own ROM, in memory only.
     *  It plays through the same AudioTrack writer and mixer as the launcher music, not a
     *  track of its own: the samples are made first (usually preloaded), the writer is
     *  started if the music was off and none exists, the music is cleared under the lock and
     *  the jingle is installed as the one shot. The launch does not wait it out: done runs
     *  after a short head start (LauncherUx.launchHeadStartMs), the game starts in its own
     *  process, and the rest rings out over its first moments from this process, which the
     *  handoff does not end. This thread then only tidies up, once the writer has consumed
     *  the shot plus a short drain for the track buffer, and only if nothing newer (the
     *  launcher back in front, its music restarted) has taken the writer over. Never a
     *  hostage: no library, no ROM, zero volume, a failed render, no writer, a stopped
     *  writer or the capped length plus 700 ms deadline all launch, each with its stage in
     *  the log, and done runs exactly once whatever happens. */
    void playLaunchJingle(String game, int choice, File rom, int volume10, Runnable done) {
        final int wanted = LauncherUx.clampLaunchSound(choice);
        final Thread t = new Thread(() -> {
            long ms = 0;
            long generation = -1;
            boolean launched = false;
            try {
                setVolume(volume10);
                if (!available()) { logJingle(wanted, ms, "no-library"); return; }
                if (rom == null || !rom.isFile()) { logJingle(wanted, ms, "no-rom"); return; }
                if (LauncherUx.volumeGain(volume10) <= 0) { logJingle(wanted, ms, "zero-volume"); return; }
                final short[] samples = launchSamples(game, wanted, rom);
                ms = samples == null ? 0 : LauncherUx.launchJingleMs(samples.length, RATE, CHANNELS);
                if (ms <= 0) { logJingle(wanted, ms, "render"); return; }
                startWriter();  // the music may be off, so no writer may exist yet
                if (!writerAlive()) { logJingle(wanted, ms, "no-writer"); return; }
                synchronized (lock) {
                    generation = gate.invalidate();  // no late music render can land under it
                    key = "";
                    closeSourceLocked();
                    gain = 0;
                    target = 0;
                    shot = samples;
                    shotAt = 0;
                    shotGain = .55;
                    launchHandoff = true;  // pausing for the game must not silence this
                    handoffGeneration = generation;
                }
                nativeBegin(generation);
                status = Status.None;  // no callback: a posted refresh must not restart it
                logJingle(wanted, ms, "playing");
                final long deadline = System.nanoTime() + (ms + 700) * 1_000_000L;
                // The head start, and no more: the game starts now and the jingle rings
                // out over it. From here this thread is cleanup only, so a stopped writer
                // or the deadline can no longer delay anything.
                Thread.sleep(LauncherUx.launchHeadStartMs(ms));
                launched = true;
                done.run();
                while (true) {
                    final boolean consumed;
                    synchronized (lock) { consumed = shot != samples; }
                    if (consumed) break;
                    if (!gate.accept(generation)) return;  // the launcher is back: not ours
                    if (!writerAlive()) { logJingle(wanted, ms, "writer-stopped"); return; }
                    if (System.nanoTime() >= deadline) { logJingle(wanted, ms, "deadline"); return; }
                    Thread.sleep(10);
                }
                Thread.sleep(250);  // drain: the writer buffer is about 128 ms at the coded size
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                logJingle(wanted, ms, "interrupted");
            } catch (Exception | LinkageError e) {
                logJingle(wanted, ms, "error");
            } finally {
                // Stop only our own handoff: if the launcher already came back and its
                // music restarted, that newer session owns the writer. A failure before
                // the shot was installed (generation still -1) stops as it always did.
                if (generation < 0 || gate.accept(generation)) {
                    try { stop(); } catch (Exception | LinkageError ignored) {}
                }
                // Our handoff is over either way, even when a newer session kept the
                // writer: leaving the flag up would mute every later pause. A newer
                // handoff has its own generation and keeps its flag.
                synchronized (lock) {
                    if (handoffGeneration == generation) launchHandoff = false;
                }
                if (!launched) done.run();
            }
        }, "launcher-jingle");
        t.setDaemon(true);
        t.start();
    }

    /** Before a game starts, and on pause: silence now, and no late render or jingle can
     *  resurrect. ensure() on the next refresh starts it again from the top. */
    void stop() {
        final long generation;
        final long stGen;
        synchronized (lock) {
            generation = gate.invalidate();
            stGen = stGate.invalidate();
            key = "";
            shot = null;
            shotAt = 0;
            launchHandoff = false;
            gain = 0;
            target = 0;
            loopEnabled = true;
            stActive = false;
            stPlaying = false;
            stMakingEnhanced = false;
            stActualEnhanced = false;
            stEnhancedFailed = false;
            stNote = "";
            stOrigFile = null;
            stEnhFile = null;
            closeSourceLocked();
        }
        if (available()) {
            nativeBegin(generation);
            nativeSoundTestBegin(stGen);
        }
        status = Status.None;  // no callback: a posted refresh must not restart it
        stopWriter();
    }

    // ---- Sound Test -------------------------------------------------------------------------

    boolean soundTestActive() {
        synchronized (lock) { return stActive; }
    }

    SoundTestStatus soundTestStatus() {
        final SoundTestStatus s = new SoundTestStatus();
        synchronized (lock) {
            s.active = stActive;
            s.playing = stPlaying;
            s.wantEnhanced = stWantEnhanced;
            s.actualEnhanced = stActualEnhanced;
            s.makingEnhanced = stMakingEnhanced;
            s.enhancedFailed = stEnhancedFailed;
            s.note = stNote;
        }
        return s;
    }

    private void notifyStatus() {
        if (onStatusChanged != null) onStatusChanged.run();
    }

    private void swapSourceLocked(File file, long off, long frms, long loopSt, long newAt, double startGain) {
        if (file == null || frms <= 0) return;
        final RandomAccessFile raf;
        try {
            raf = new RandomAccessFile(file, "r");
        } catch (IOException e) {
            return;
        }
        closeSourceLocked();
        source = raf;
        dataOffset = off;
        frames = frms;
        loopStart = loopSt;
        at = Math.max(0L, Math.min(newAt, frms - 1));
        gain = startGain;
        target = 1;
    }

    void playSoundTest(String game, int songNumber, File rom, File madeMusicDir,
                       boolean wantEnhanced, boolean loop, int volume10) {
        setVolume(volume10);
        if (!available() || rom == null || !rom.isFile() || songNumber < 0) {
            stopSoundTest();
            return;
        }
        final long homeGen;
        final long stGen;
        synchronized (lock) {
            homeGen = gate.invalidate();
            stGen = stGate.invalidate();
            key = "";
            closeSourceLocked();
            gain = 0;
            target = 0;
            loopEnabled = loop;
            stActive = true;
            stPlaying = true;
            stWantEnhanced = wantEnhanced;
            stActualEnhanced = false;
            stMakingEnhanced = false;
            stEnhancedFailed = false;
            stNote = "";
            stRom = rom;
            stMadeDir = madeMusicDir;
            stSongNumber = songNumber;
            stCurrentGen = stGen;
            stOrigFile = null;
            stEnhFile = null;
        }
        nativeBegin(homeGen);
        nativeSoundTestBegin(stGen);
        startWriter();
        final File homeCache = new File(new File(context.getFilesDir(), "music"), game + ".wav");
        final File origTmp = new File(context.getCacheDir(), "sound_test_orig.wav");
        final Thread origThread = new Thread(() -> {
            final long[] info;
            try {
                info = nativeSoundTestOriginal(rom.getAbsolutePath(), songNumber,
                        homeCache.getAbsolutePath(), origTmp.getAbsolutePath(), stGen);
            } catch (RuntimeException e) {
                return;
            }
            if (!stGate.accept(stGen)) return;
            if (info == null || info.length < 6 || info[1] <= 0 || info[3] != RATE || info[4] != CHANNELS) {
                synchronized (lock) {
                    if (!stGate.accept(stGen)) return;
                    if (!stActualEnhanced && !stMakingEnhanced) {
                        stPlaying = false;
                        stNote = "Could not play this song from your ROM.";
                    }
                }
                notifyStatus();
                return;
            }
            final File srcFile = info[5] == 1L ? homeCache : origTmp;
            synchronized (lock) {
                if (!stGate.accept(stGen) || !stPlaying) return;
                stOrigFile = srcFile;
                stOrigData = info[0];
                stOrigFrames = info[1];
                stOrigLoop = info[2];
                if (!stActualEnhanced) {
                    swapSourceLocked(stOrigFile, stOrigData, stOrigFrames, stOrigLoop, 0, 0);
                }
            }
            notifyStatus();
        }, "sound-test-orig");
        origThread.setDaemon(true);
        origThread.start();

        if (wantEnhanced && madeMusicDir != null) {
            startSoundTestEnhanced(rom, madeMusicDir, songNumber, stGen);
        } else {
            notifyStatus();
        }
    }

    private void startSoundTestEnhanced(File rom, File madeMusicDir, int songNumber, long stGen) {
        final boolean ready = enhancedReady(rom, madeMusicDir, songNumber);
        synchronized (lock) {
            if (!stGate.accept(stGen) || !stPlaying) return;
            stMakingEnhanced = true;
            stEnhancedFailed = false;
            stNote = ready ? "Loading Enhanced..." : "Making Enhanced version in background...";
        }
        notifyStatus();
        final File enhTmp = new File(context.getCacheDir(), "sound_test_enh.wav");
        final Thread enhThread = new Thread(() -> {
            final long[] info;
            try {
                info = nativeSoundTestEnhanced(rom.getAbsolutePath(), madeMusicDir.getAbsolutePath(),
                        songNumber, enhTmp.getAbsolutePath(), stGen);
            } catch (RuntimeException e) {
                synchronized (lock) {
                    if (!stGate.accept(stGen)) return;
                    stMakingEnhanced = false;
                    stEnhancedFailed = true;
                    stNote = "Enhanced version unavailable; playing Original.";
                }
                notifyStatus();
                return;
            }
            if (!stGate.accept(stGen)) return;
            if (info == null || info.length < 5 || info[1] <= 0 || info[3] != RATE || info[4] != CHANNELS) {
                synchronized (lock) {
                    if (!stGate.accept(stGen)) return;
                    stMakingEnhanced = false;
                    stEnhancedFailed = true;
                    stNote = "Enhanced version unavailable; playing Original.";
                }
                notifyStatus();
                return;
            }
            synchronized (lock) {
                if (!stGate.accept(stGen) || !stPlaying) return;
                stMakingEnhanced = false;
                stEnhancedFailed = false;
                stEnhFile = enhTmp;
                stEnhData = info[0];
                stEnhFrames = info[1];
                stEnhLoop = info[2];
                if (stWantEnhanced) {
                    final long newAt = (source != null && frames > 0)
                            ? LauncherUx.seekFrameForSwitch(at, RATE, stEnhFrames, RATE, stEnhLoop, loopEnabled)
                            : 0L;
                    swapSourceLocked(stEnhFile, stEnhData, stEnhFrames, stEnhLoop, newAt,
                            source != null ? Math.max(gain, 0.8) : 0.0);
                    stActualEnhanced = true;
                    stNote = "";
                }
            }
            notifyStatus();
        }, "sound-test-enh");
        enhThread.setDaemon(true);
        enhThread.start();
    }

    void setSoundTestEnhanced(boolean wantEnhanced) {
        final File rom;
        final File madeDir;
        final int songNum;
        final long gen;
        boolean kickEnhanced = false;
        synchronized (lock) {
            if (!stActive || !stPlaying) return;
            stWantEnhanced = wantEnhanced;
            if (!wantEnhanced) {
                if (stActualEnhanced && stOrigFile != null && stOrigFrames > 0) {
                    final long newAt = LauncherUx.seekFrameForSwitch(at, RATE, stOrigFrames, RATE,
                            stOrigLoop, loopEnabled);
                    swapSourceLocked(stOrigFile, stOrigData, stOrigFrames, stOrigLoop, newAt, Math.max(gain, 0.8));
                    stActualEnhanced = false;
                }
                stNote = "";
                rom = null; madeDir = null; songNum = -1; gen = 0;
            } else if (stEnhFile != null && stEnhFrames > 0) {
                if (!stActualEnhanced) {
                    final long newAt = (source != null && frames > 0)
                            ? LauncherUx.seekFrameForSwitch(at, RATE, stEnhFrames, RATE, stEnhLoop, loopEnabled)
                            : 0L;
                    swapSourceLocked(stEnhFile, stEnhData, stEnhFrames, stEnhLoop, newAt, Math.max(gain, 0.8));
                    stActualEnhanced = true;
                }
                stNote = "";
                rom = null; madeDir = null; songNum = -1; gen = 0;
            } else if (!stMakingEnhanced && stRom != null && stMadeDir != null) {
                rom = stRom; madeDir = stMadeDir; songNum = stSongNumber; gen = stCurrentGen;
                kickEnhanced = true;
            } else {
                rom = null; madeDir = null; songNum = -1; gen = 0;
            }
        }
        if (kickEnhanced) {
            startSoundTestEnhanced(rom, madeDir, songNum, gen);
        } else {
            notifyStatus();
        }
    }

    void setSoundTestLoop(boolean loop) {
        synchronized (lock) { loopEnabled = loop; }
    }

    void stopSoundTestPlayback() {
        final long stGen;
        synchronized (lock) {
            stGen = stGate.invalidate();
            closeSourceLocked();
            gain = 0;
            target = 0;
            stPlaying = false;
            stMakingEnhanced = false;
            stActualEnhanced = false;
            stEnhancedFailed = false;
            stNote = "";
            stOrigFile = null;
            stEnhFile = null;
        }
        if (available()) nativeSoundTestBegin(stGen);
        notifyStatus();
    }

    void stopSoundTest() {
        final long stGen;
        synchronized (lock) {
            stGen = stGate.invalidate();
            closeSourceLocked();
            key = "";
            gain = 0;
            target = 0;
            loopEnabled = true;
            stActive = false;
            stPlaying = false;
            stMakingEnhanced = false;
            stActualEnhanced = false;
            stEnhancedFailed = false;
            stNote = "";
            stOrigFile = null;
            stEnhFile = null;
        }
        if (available()) nativeSoundTestBegin(stGen);
        // Clean up temporary Sound Test WAVs (home cache and made-music remain untouched).
        //noinspection ResultOfMethodCallIgnored
        new File(context.getCacheDir(), "sound_test_orig.wav").delete();
        //noinspection ResultOfMethodCallIgnored
        new File(context.getCacheDir(), "sound_test_enh.wav").delete();
    }

    private void closeSourceLocked() {
        if (source != null) {
            try { source.close(); } catch (IOException ignored) {}
            source = null;
        }
        frames = 0;
        at = 0;
    }

    // ---- AudioTrack writer ------------------------------------------------------------------

    private synchronized void startWriter() {
        if (writerRunning) return;
        final int min = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_STEREO,
                AudioFormat.ENCODING_PCM_16BIT);
        if (min <= 0) return;
        final AudioTrack tr;
        try {
            tr = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build())
                    .setAudioFormat(new AudioFormat.Builder()
                            .setSampleRate(RATE)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                            .build())
                    .setBufferSizeInBytes(Math.max(min, CHUNK_FRAMES * CHANNELS * 2 * 4))
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .build();
        } catch (RuntimeException e) {
            return;
        }
        if (tr.getState() != AudioTrack.STATE_INITIALIZED) { tr.release(); return; }
        requestFocus();
        track = tr;
        writerRunning = true;
        tr.play();
        writer = new Thread(this::writeLoop, "launcher-audio");
        writer.setDaemon(true);
        writer.start();
    }

    private synchronized void stopWriter() {
        writerRunning = false;
        final AudioTrack tr = track;
        track = null;
        writer = null;
        if (tr != null) {
            try { tr.pause(); tr.flush(); } catch (RuntimeException ignored) {}
            tr.release();
        }
        abandonFocus();
    }

    private void requestFocus() {
        final AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (am == null) return;
        focusHeld = true;
        if (Build.VERSION.SDK_INT >= 26) {
            focusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build())
                    .setOnAudioFocusChangeListener(change ->
                            focusHeld = change == AudioManager.AUDIOFOCUS_GAIN)
                    .build();
            am.requestAudioFocus(focusRequest);
        }
    }

    private void abandonFocus() {
        final AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (am != null && focusRequest != null && Build.VERSION.SDK_INT >= 26) {
            am.abandonAudioFocusRequest(focusRequest);
        }
        focusRequest = null;
        focusHeld = true;
    }

    private void writeLoop() {
        final short[] out = new short[CHUNK_FRAMES * CHANNELS];
        final byte[] bytes = new byte[CHUNK_FRAMES * CHANNELS * 2];
        while (writerRunning) {
            final AudioTrack tr = track;
            if (tr == null) return;
            final boolean audible;
            synchronized (lock) {
                // The music obeys audio focus; a launch jingle does not. The game it
                // launched takes focus from its own process a moment in, and pausing
                // the shot there would cut the sound the player asked for. It is this
                // app's own short jingle over this app's own game, capped under five
                // seconds, and the music source stays focus-gated inside the mix.
                audible = (focusHeld && source != null && (gain > 0 || target > 0))
                        || (shot != null && shotAt + 1 < shot.length);
                if (audible) mixLocked(out, bytes, focusHeld);
            }
            if (!audible) {
                try { Thread.sleep(25); } catch (InterruptedException e) { return; }
                continue;
            }
            final int n = tr.write(out, 0, out.length);
            if (n < 0) return;
        }
    }

    /** One chunk: the track read in place (wrapping at its real loop start), faded, with any
     *  one-shot mixed over it, all at the quadratic volume. Caller holds the lock; the file
     *  reads are one contiguous span per loop segment, so the lock is held briefly. */
    private void mixLocked(short[] out, byte[] bytes, boolean musicAudible) {
        java.util.Arrays.fill(out, (short) 0);
        final double gainFrom = gain;
        gain = LauncherUx.fadeStep(gain, target, CHUNK_FRAMES, RATE);
        if (musicAudible && source != null && frames > 0 && (gainFrom > 0 || gain > 0)) {
            int doneFrames = 0;
            while (doneFrames < CHUNK_FRAMES) {
                if (at >= frames) {
                    if (!loopEnabled) {
                        closeSourceLocked();
                        gain = 0;
                        target = 0;
                        stPlaying = false;
                        break;
                    }
                    at = LauncherUx.loopFrame(at, frames, loopStart);
                }
                final int span = (int) Math.min(CHUNK_FRAMES - doneFrames, frames - at);
                if (span <= 0) break;
                final int want = span * CHANNELS * 2;
                int got = 0;
                try {
                    source.seek(dataOffset + at * CHANNELS * 2L);
                    while (got < want) {
                        final int n = source.read(bytes, got, want - got);
                        if (n < 0) break;
                        got += n;
                    }
                } catch (IOException e) {
                    closeSourceLocked();
                    break;
                }
                final int have = got / (CHANNELS * 2);
                for (int i = 0; i < have; i++) {
                    final double g = LauncherUx.lerp(gainFrom, gain,
                            (doneFrames + i) / (double) CHUNK_FRAMES) * volume;
                    for (int ch = 0; ch < CHANNELS; ch++) {
                        final int b = (i * CHANNELS + ch) * 2;
                        final int v = (bytes[b] & 0xFF) | (bytes[b + 1] << 8);
                        out[(doneFrames + i) * CHANNELS + ch] = clamp16(v * g);
                    }
                }
                at += have;
                doneFrames += Math.max(have, span);  // a short file pads with silence, never spins
                if (have < span) at = frames;        // and loops next chunk
            }
        }
        if (shot != null) {
            for (int i = 0; i < CHUNK_FRAMES && shotAt + 1 < shot.length; i++) {
                for (int ch = 0; ch < CHANNELS; ch++) {
                    final int o = i * CHANNELS + ch;
                    out[o] = clamp16(out[o] + shot[shotAt + ch] * shotGain * volume);
                }
                shotAt += CHANNELS;
            }
            if (shotAt + 1 >= shot.length) { shot = null; shotAt = 0; }
        }
    }

    private static short clamp16(double v) {
        return (short) Math.max(-32768, Math.min(32767, Math.round(v)));
    }
}
