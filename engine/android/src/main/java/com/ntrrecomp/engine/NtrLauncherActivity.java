package com.ntrrecomp.engine;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.KeyEvent;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * The start screen: bring in your own DS ROM (and, if you like, a save from another emulator), then play. The ROM
 * and the save are copied into the app's own storage; the originals are only read. A save is never overwritten without
 * a dated backup next to it.
 */
public class NtrLauncherActivity extends Activity {
    private static final int PICK_ROM = 1, PICK_SAVE = 2, EXPORT_SAVE = 3, PICK_MODULE = 4, PICK_OLD_ROM = 5,
            EXPORT_SUITE_BUNDLE = 6, IMPORT_SUITE_BUNDLE = 7, PICK_TEST_STATE = 8, PICK_SAVE_PACK = 9, PICK_TROPHY_ICONS = 10;

    private static final String MODULE_HELP = "The game is compiled from your ROM on this phone once, so nothing from "
            + "the game is downloaded. It takes a few minutes, once.";

    private static final String SUITE_PREFS = "suite_prefs", PREF_SELECTED_GAME = "selected_game";

    private GameRegistry registry;
    private GameConfig cfg;
    private LauncherLook look;
    private LauncherMusic music;
    private boolean building;
    private boolean musicSuspended;  // launching or paused: a posted refresh must not restart it
    private boolean launching;       // a jingle handoff is in flight: one launch only

    private File gameFiles() { return GameRegistry.filesDir(this, cfg); }

    private File rom() { return new File(gameFiles(), cfg.romRelPath); }

    /** The recompiled game, for a shell APK (cfg.shell): frontend main.cpp loads it from here when present. */
    private File module() { return new File(gameFiles(), "game/" + cfg.moduleLibName); }

    /** True when the app was updated since the game was built (GameBuilder.moduleStale, the
     *  same check the launcher status shows). */
    private boolean moduleStale() { return GameBuilder.moduleStale(this, cfg); }

    private File save() throws IOException { return RegionSave.resolve(gameFiles(), rom(), cfg.saveRelPath); }

    /** The resume state the game writes when it quits or goes to the background (frontend main.cpp). */
    private File resume(String ext) {
        File files = gameFiles(), current = rom();
        try {
            return new File(RegionStates.prepare(files, current), "resume." + ext);
        } catch (IOException e) {
            // A missing preview must not crash the launcher. Game startup retries before loading.
            return new File(RegionStates.directory(files, current), "resume." + ext);
        }
    }

    /** Intent extra from the game (NtrGameActivity.restartWithResume): continue it again at once, in a fresh process. */
    static final String EXTRA_RELAUNCH = "relaunch";

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
    }

    /** Continue, once the old game process has exited (SDL's native side starts once per process), or after 4 s. */
    private void relaunchWhenGameGone(long until) {
        boolean alive = false;
        final android.app.ActivityManager am = (android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE);
        final java.util.List<android.app.ActivityManager.RunningAppProcessInfo> procs = am.getRunningAppProcesses();
        if (procs != null)
            for (android.app.ActivityManager.RunningAppProcessInfo p : procs)
                if (p.processName.equals(getPackageName() + ":game")) alive = true;
        if (alive && System.currentTimeMillis() < until) {
            getWindow().getDecorView().postDelayed(() -> relaunchWhenGameGone(until), 100);
            return;
        }
        musicSuspended = true;
        if (music != null) music.stop();  // silence before the game, whatever the route in
        startActivity(new Intent(this, cfg.gameActivityClass)
                .putExtra(NtrGameActivity.EXTRA_GAME_ID, cfg.gameId)
                .putExtra(NtrGameActivity.EXTRA_CONTINUE, true));
    }

    private void launchGame(Intent intent) { launchGame(intent, false); }

    private void launchGame(Intent intent, boolean userPlayOrContinue) {
        if (launching) return;
        launching = true;
        musicSuspended = true;
        intent.putExtra(NtrGameActivity.EXTRA_GAME_ID, cfg.gameId);
        final SharedPreferences ux = getSharedPreferences(SUITE_PREFS, MODE_PRIVATE);
        final int sounds = ux.getInt(LauncherUx.KEY_LAUNCHER_SOUNDS, 0);
        final int launchSound = ux.getInt(LauncherUx.KEY_LAUNCH_SOUND, LauncherUx.LAUNCH_PUZZLE);
        if (userPlayOrContinue && music != null
                && LauncherUx.launchJingleWanted(sounds, launchSound, rom().isFile(), straightToGame())) {
            // Music stops inside; the chosen jingle (that game's ROM, in memory, preloaded)
            // gets a short head start with the launcher in front, then the game starts and
            // the rest rings out over it. Any failure launches at once, and Off never
            // delays anything.
            music.playLaunchJingle(cfg.gameId, launchSound, rom(),
                    ux.getInt(LauncherUx.KEY_VOLUME, LauncherUx.DEFAULT_VOLUME),
                    () -> look.root.post(() -> {
                        if (!isFinishing()) startActivity(intent);
                    }));
            return;
        }
        if (music != null) music.stop();
        startActivity(intent);
    }

    /** A benchmark or a continue relaunch goes straight to the game: no intro, no music. */
    private boolean straightToGame() {
        final Intent in = getIntent();
        return in != null && (in.getIntExtra("bench_frames", 0) > 0
                || in.getBooleanExtra(EXTRA_RELAUNCH, false));
    }

    /** The selected game's track, from its own ROM (never a hardcoded path), at the end of
     *  every refresh. The same want again is a no-op inside LauncherMusic. */
    private void ensureMusic() {
        if (music == null || musicSuspended || straightToGame()) return;
        final SharedPreferences ux = getSharedPreferences(SUITE_PREFS, MODE_PRIVATE);
        music.ensure(cfg.gameId, ux.getString(LauncherUx.musicKey(cfg.gameId), ""), rom(),
                ux.getInt(LauncherUx.KEY_VOLUME, LauncherUx.DEFAULT_VOLUME));
        if (LauncherUx.launchJingleWanted(ux.getInt(LauncherUx.KEY_LAUNCHER_SOUNDS, 0),
                ux.getInt(LauncherUx.KEY_LAUNCH_SOUND, LauncherUx.LAUNCH_PUZZLE),
                rom().isFile(), false))
            music.preloadLaunch(cfg.gameId,
                    ux.getInt(LauncherUx.KEY_LAUNCH_SOUND, LauncherUx.LAUNCH_PUZZLE), rom());
    }

    /** The PC launcher's --game / --continue / --start (GitHub issue #134), as intent extras, from adb or a shortcut app:
     *  am start -n com.phantomtracks.app/.LauncherActivity --es game st [--ez continue true | --ez start true].
     *  A game that is not installed, or needs building first, opens on the launcher as from a tap (refresh() starts that
     *  build); an unknown game id leaves the launcher as it was. Each extra is used once, so coming back from the game
     *  shows the launcher. */
    private void startFromIntent() {
        final Intent in = getIntent();
        if (in == null || building) return;
        final String id = in.getStringExtra("game");
        final boolean cont = in.getBooleanExtra("continue", false);
        final boolean start = in.getBooleanExtra("start", false);
        in.removeExtra("game");
        in.removeExtra("continue");
        in.removeExtra("start");
        if (id != null && registry.isSuite()) {
            boolean known = false;
            for (GameConfig g : registry.games()) known |= g.gameId.equals(id);
            if (!known) {
                android.util.Log.w("NtrLauncher", "intent extra game=" + id + ": no such game");
                return;
            }
            selectGame(registry.byId(id));
        }
        if (!cont && !start) return;
        final boolean ready = rom().isFile() && (!cfg.shell || module().isFile()) && !moduleStale();
        if (!ready) return;
        final Intent game = new Intent(this, cfg.gameActivityClass);
        if (cont) game.putExtra(NtrGameActivity.EXTRA_CONTINUE, true);
        launchGame(game);
    }

    @Override
    protected void onCreate(Bundle state) {
        UiLanguage.select(getSharedPreferences(LauncherUx.PREFS, MODE_PRIVATE).getInt(UiLanguage.KEY, 0));
        super.onCreate(state);
        registry = GameRegistry.of(this);
        final String savedId = getSharedPreferences(SUITE_PREFS, MODE_PRIVATE).getString(PREF_SELECTED_GAME, "");
        cfg = registry.byId(savedId);
        look = new LauncherLook(this, cfg);
        // A status change (making, on, failed) re-renders so the help line stays honest; posted,
        // never re-entrant, and the refresh it causes is a same-key no-op for the music.
        music = new LauncherMusic(this, () -> look.root.post(this::refresh));
        look.setMusic(music);
        setContentView(look.root);
        refresh();
        final Intent in = getIntent();
        // Every time the launcher opens: a fresh onCreate only, so rotation, restore and
        // returning from a game never replay it. splash_seen is retired, never read or written.
        look.maybeShowSplash(in != null && in.getIntExtra("bench_frames", 0) > 0,
                in != null && in.getBooleanExtra(EXTRA_RELAUNCH, false), false, state == null);
    }

    private void selectGame(GameConfig next) {
        if (next == cfg) { refresh(); return; }  // page may have changed (Settings/About -> hero)
        cfg = next;
        getSharedPreferences(SUITE_PREFS, MODE_PRIVATE).edit().putString(PREF_SELECTED_GAME, cfg.gameId).apply();
        look.setGameConfig(cfg);
        refresh();
        // Selection only changes the game, its music and the preload (in refresh): no
        // sound here. The launch sound is on Play, Start and Resume only (launchGame).
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (!building && registry != null && registry.isSuite() &&
                (keyCode == KeyEvent.KEYCODE_BUTTON_L1 || keyCode == KeyEvent.KEYCODE_BUTTON_R1)) {
            final java.util.List<GameConfig> list = registry.games();
            if (list.size() > 1) {
                int idx = 0;
                for (int i = 0; i < list.size(); i++) if (list.get(i) == cfg) { idx = i; break; }
                final int dir = (keyCode == KeyEvent.KEYCODE_BUTTON_R1) ? 1 : -1;
                selectGame(list.get((idx + dir + list.size()) % list.size()));
                return true;
            }
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override
    protected void onResume() {
        super.onResume();
        launching = false;
        musicSuspended = false;
        look.hideSystemBars();
        refresh();
        UpdateCheck.maybeCheck(this, cfg, prefs(), this::refresh);
        if (cfg.shell && !building && OptimizeService.running()) {
            if (!registry.isSuite() || cfg.gameId.equals(OptimizeService.activeGameId)) buildGame(false);
        }
        // (a migration's build of another ROM, left when its game ended without quitting: not needed any more)
        if (!building && !migrationReady) GameBuilder.deleteTree(Migrate.module(gameFiles(), cfg).getParentFile());
        // Benchmark from adb (the game activity is not exported): am start -n <pkg>/<LauncherActivity>
        //   --ei bench_frames 1320 [--ez bench_continue true]  ->  the game unpaced, quits after N frames, log "bench:".
        if (getIntent() != null && getIntent().getIntExtra("bench_frames", 0) > 0) {
            final int n = getIntent().getIntExtra("bench_frames", 0);
            final boolean cont = getIntent().getBooleanExtra("bench_continue", false);
            getIntent().removeExtra("bench_frames");
            // (--ez bench_paced true: at the DS's 60 fps like normal play, to see whether it holds and at what CPU cost)
            final boolean paced = getIntent().getBooleanExtra("bench_paced", false);
            launchGame(new Intent(this, cfg.gameActivityClass).putExtra("unpaced", !paced).putExtra("exit_after", n)
                    .putExtra(NtrGameActivity.EXTRA_CONTINUE, cont));
        }
        startFromIntent();
        if (getIntent() != null && getIntent().getBooleanExtra(EXTRA_RELAUNCH, false)) {
            getIntent().removeExtra(EXTRA_RELAUNCH);
            if (resume("state").isFile()) relaunchWhenGameGone(System.currentTimeMillis() + 4000);
        }
    }

    @Override
    protected void onPause() {
        musicSuspended = true;
        super.onPause();
        // Background or a game: silence, and onResume restarts it. The one exception is
        // a launch jingle ringing out over the game just started: this pause is that
        // game arriving, and the jingle thread stops it itself when it ends.
        if (music != null && !music.launchHandoff()) music.stop();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) look.hideSystemBars();
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        return look.onKey(e) || super.dispatchKeyEvent(e);
    }

    @SuppressWarnings("deprecation")
    @Override
    public void onBackPressed() {
        if (look.handleBack()) return;
        super.onBackPressed();
    }

    private SharedPreferences prefs() { return getSharedPreferences(cfg.prefsName, MODE_PRIVATE); }

    /** Builds the start screen (LauncherLook: the KH Birth by Sleep port's style). */
    private void refresh() {
        final LauncherLook.HeroState hs = new LauncherLook.HeroState();
        hs.hasRom = rom().isFile();
        hs.hasModule = !cfg.shell || module().isFile();
        hs.moduleStale = moduleStale();
        hs.hasResume = resume("state").isFile();
        if (hs.hasResume) hs.resumeTime = resumeTime();
        if (hs.hasRom) hs.romSummary = rom().getName() + " (" + (rom().length() >> 20) + " MB)";
        if (hs.hasRom) hs.romNote = PatchedRom.note(rom(), prefs(), () -> runOnUiThread(this::refresh));
        hs.foreignMigrateCount = hs.hasRom ? Migrate.foreign(gameFiles(), rom()).size() : 0;
        hs.updateAvailable = UpdateCheck.available(cfg, prefs());
        hs.showMoveFromStandalone = registry.isSuite() && !SuiteImporter.isImported(gameFiles());
        hs.showMoveToSuite = !registry.isSuite();
        final File tsDir = new File(gameFiles(), "teststates");
        final File[] tsFiles = tsDir.listFiles();
        if (tsFiles != null) {
            java.util.Arrays.sort(tsFiles);
            for (File f : tsFiles) {
                if (f.isFile() && f.getName().endsWith(".state")) hs.testStates.add(f);
            }
        }
        if (hs.moduleStale && !building && hs.hasRom) {
            look.root.post(() -> buildGame(true));
        }

        look.render(hs, new LauncherLook.Host() {
            @Override public void onSelectGame(GameConfig g) { selectGame(g); }
            @Override public void onContinue() {
                launchGame(new Intent(NtrLauncherActivity.this, cfg.gameActivityClass)
                        .putExtra(NtrGameActivity.EXTRA_CONTINUE, true), true);
            }
            @Override public void onStartGame() {
                launchGame(new Intent(NtrLauncherActivity.this, cfg.gameActivityClass), true);
            }
            @Override public void onBuildGame() { buildGame(false); }
            @Override public void onPickRom() { pick(PICK_ROM); }
            @Override public void onPickModule() { pick(PICK_MODULE); }
            @Override public void onSaveFile() { saveFile(); }
            @Override public void onGameRom() { gameRom(); }
            @Override public void onMigrate() { migrate(); }
            @Override public void onUninstall() { uninstallGame(); }
            @Override public void onMoveFromStandalone() { moveFromStandalone(); }
            @Override public void onExportSuiteBundle() { exportSuiteBundle(); }
            @Override public void onAchievements() {
                if (cfg.achievementsHandler != null) {
                    final File achFile = new File(gameFiles(), "saves/achievements.txt");
                    cfg.achievementsHandler.show(NtrLauncherActivity.this, achFile, false, NtrLauncherActivity.this::refresh);
                }
            }
            @Override public void onInstallUpdate() {
                UpdateCheck.install(NtrLauncherActivity.this, cfg, prefs());
            }
            @Override public void onReportBug() { BugReport.share(NtrLauncherActivity.this, cfg); }
            @Override public void onOpenGitHub() {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/dguillot-gh/phantom-tracks")));
            }
            @Override public void onViewLog() { showLogDialog(); }
            @Override public void onImportTestState() { pick(PICK_TEST_STATE); }
            @Override public void onImportSavePack() { pick(PICK_SAVE_PACK); }
            @Override public void onImportTrophyIcons() { pick(PICK_TROPHY_ICONS); }
            @Override public void onLaunchTestState(File stateFile) {
                launchGame(new Intent(NtrLauncherActivity.this, cfg.gameActivityClass)
                        .putExtra("dev", true)
                        .putExtra("load_state", stateFile.getAbsolutePath()));
            }
            @Override public void onRefresh() { refresh(); }
        });
        ensureMusic();  // at t=0 of the intro, and after every change; same key never restarts
    }

    private void showLogDialog() {
        final File logFile = new File(gameFiles(), "log.txt");
        if (!logFile.isFile()) {
            look.dialog().setTitle(UiLanguage.tr("Log")).setMessage(UiLanguage.tr("No log.txt recorded yet. Run the game first."))
                    .setPositiveButton(UiLanguage.tr("OK"), null).show();
            return;
        }
        final StringBuilder sb = new StringBuilder();
        try (BufferedReader r = new BufferedReader(new FileReader(logFile))) {
            final java.util.LinkedList<String> tail = new java.util.LinkedList<>();
            for (String line; (line = r.readLine()) != null;) {
                tail.add(line);
                if (tail.size() > 80) tail.removeFirst();
            }
            for (String line : tail) sb.append(line).append('\n');
        } catch (IOException e) {
            sb.append(UiLanguage.tr("Could not read log: ")).append(e.getMessage());
        }
        look.dialog().setTitle("log.txt (last 80 lines)")
                .setMessage(sb.toString())
                .setPositiveButton(UiLanguage.tr("Share bug report"), (d, w) -> BugReport.share(this, cfg))
                .setNegativeButton(UiLanguage.tr("Close"), null).show();
    }

    private void saveFile() {
        final File current;
        try { current = save(); }
        catch (IOException e) { look.dialog().setMessage(e.getMessage()).setPositiveButton(UiLanguage.tr("OK"), null).show(); return; }
        final String when = current.isFile() ? UiLanguage.tr("Last saved: ") + new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US)
                .format(new Date(current.lastModified())) : "No save yet (the game makes one when you save in it).";
        look.dialog().setTitle(UiLanguage.tr("Save file")).setMessage(UiLanguage.korean() ? when + "\n\nmelonDS 저장 파일(.sav)을 가져오면 기존 파일은 날짜별로 백업됩니다. 내보내면 사본이 생성됩니다." : when + "\n\nImport a save from melonDS (.sav): the save "
                        + "already here is kept as a dated backup. Export copies the save out.")
                .setPositiveButton(UiLanguage.tr("Import\u2026"), (d, w) -> pick(PICK_SAVE))
                .setNeutralButton(UiLanguage.tr("Export\u2026"), (d, w) -> {
                    final Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                    i.addCategory(Intent.CATEGORY_OPENABLE);
                    i.setType("application/octet-stream");
                    i.putExtra(Intent.EXTRA_TITLE, RegionalFiles.get().legacy.equals(cfg.saveRelPath)
                            ? cfg.exportSaveName.replace(".sav", "-" + RegionSave.gameCode(rom()) + ".sav") : cfg.exportSaveName);
                    startActivityForResult(i, EXPORT_SAVE);
                })
                .setNegativeButton(UiLanguage.tr("Back"), null).show();
    }

    private void gameRom() {
        final AlertDialog.Builder b = look.dialog().setTitle(UiLanguage.tr("Game ROM")).setMessage(UiLanguage.tr("Ready: ") + rom().getName() + " ("
                        + (rom().length() >> 20) + UiLanguage.tr(" MB)\n\nChoose the ROM again to replace it. Saves and save "
                        + "states stay.") + (cfg.shell ? UiLanguage.tr("\n\nGame module: ") + (module().isFile()
                        ? (module().length() >> 20) + " MB, " + new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US)
                        .format(new Date(module().lastModified())) : UiLanguage.tr("none")) + "." + optimisedText() : ""))
                .setPositiveButton(UiLanguage.tr("Choose ROM\u2026"), (d, w) -> pick(PICK_ROM))
                .setNegativeButton(UiLanguage.tr("Back"), null);
        b.show();
    }

    /** How the game was built, for the Game ROM dialog (GameOptimizer writes game/optimised.txt). */
    private String optimisedText() {
        if (!GameOptimizer.available(this)) return "";
        if (OptimizeService.running() && (!registry.isSuite() || cfg.gameId.equals(OptimizeService.activeGameId)))
            return "\n\nBuilding: " + OptimizeService.progress() + "%";
        final File done = new File(gameFiles(), "game/optimised.txt");
        if (done.isFile()) {
            try (BufferedReader r = new BufferedReader(new FileReader(done))) {
                final String how = r.readLine(), cache = r.readLine();  // (the second line: the object cache's)
                return "\n\nBuilt with " + how + (cache == null ? "" : "\n\n" + cache);
            } catch (IOException ignored) {
                // (fall through)
            }
        }
        if (!module().isFile()) return "";
        final String cache = tccCacheLine();
        return "\n\nBuilt with the quick compiler (TinyCC)." + (cache == null ? "" : "\n\n" + cache);
    }

    /** The TinyCC build's line from its object cache (game_compile.cpp writes it), or null. */
    private String tccCacheLine() {
        try (BufferedReader r = new BufferedReader(new FileReader(new File(gameFiles(), "game/objcache/tcc/last-build.txt")))) {
            return r.readLine();
        } catch (IOException e) {
            return null;
        }
    }

    /** When the resume state was written ("MM-DD HH:MM", from resume.txt). */
    private String resumeTime() {
        try (BufferedReader r = new BufferedReader(new FileReader(resume("txt")))) {
            final String line = r.readLine();
            if (line != null && !line.isEmpty()) return line.trim();
        } catch (IOException ignored) {
            // (no time: the file's date instead)
        }
        return new SimpleDateFormat("MM-dd HH:mm", Locale.US).format(new Date(resume("state").lastModified()));
    }

    private void pick(int request) {
        final Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        startActivityForResult(i, request);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        final Uri uri = data.getData();
        if (request == LauncherLook.REQUEST_BACKGROUND) {
            final String error = look.importBackground(uri);
            refresh();
            if (error != null) look.dialog().setMessage(error).setPositiveButton(UiLanguage.tr("OK"), null).show();
            return;
        }
        // Large copies off the UI thread.
        new Thread(() -> {
            String message;
            try {
                if (request == PICK_OLD_ROM) message = importOldRom(uri);
                else if (request == PICK_ROM) message = importRom(uri);
                else if (request == PICK_MODULE) message = importModule(uri);
                else if (request == PICK_SAVE) message = importSave(uri);
                else if (request == EXPORT_SUITE_BUNDLE) {
                    try (OutputStream out = getContentResolver().openOutputStream(uri)) {
                        if (out == null) throw new IOException("cannot write bundle");
                        RegionSave.prepare(gameFiles(), rom());
                        final int n = SuiteImporter.exportBundle(gameFiles(), prefsXmlFile(), out);
                        message = UiLanguage.tr("Exported ") + n + UiLanguage.tr(" files for Phantom Tracks (ROM excluded).");
                    }
                } else if (request == IMPORT_SUITE_BUNDLE) {
                    try (InputStream in = getContentResolver().openInputStream(uri)) {
                        if (in == null) throw new IOException("cannot open bundle");
                        final SuiteImporter.ImportResult res = SuiteImporter.importBundle(in, gameFiles(), prefsXmlFile());
                        message = res.message;
                    }
                } else if (request == PICK_TEST_STATE) {
                    message = importTestState(uri);
                } else if (request == PICK_SAVE_PACK) {
                    message = importSavePack(uri);
                } else if (request == PICK_TROPHY_ICONS) {
                    message = importTrophyIcons(uri);
                } else message = exportSave(uri);
            } catch (IOException e) {
                message = UiLanguage.tr("That did not work: ") + UiLanguage.tr(e.getMessage());
            }
            if (request == PICK_OLD_ROM && message == null) {  // (that ROM: build it, then open the slot)
                final Migrate.Foreign f = migrating;
                runOnUiThread(() -> migrateSlot(f));
                return;
            }
            final String m = message;
            final boolean build = cfg.shell && request == PICK_ROM && m.startsWith("Game ROM ready");
            runOnUiThread(() -> {
                refresh();
                if (build) buildGame(false);  // (a new ROM needs its own game)
                else new AlertDialog.Builder(this).setMessage(UiLanguage.tr(m)).setPositiveButton(UiLanguage.tr("OK"), null).show();
            });
        }).start();
    }

    /**
     * Shell APK: builds files/game/<moduleLibName> from the ROM on the phone, with a progress bar. With the phone
     * clang in the APK (GameOptimizer.available), OptimizeService builds it with clang (a notification shows the
     * progress too, and the build carries on outside the app; TinyCC is its fallback); else TinyCC here (GameBuilder).
     */
    private void buildGame(boolean afterUpdate) {
        if (building) return;
        building = true;
        final boolean clang = GameOptimizer.available(this);
        final String title = afterUpdate ? UiLanguage.tr("Updating ") + UiLanguage.tr(cfg.shortTitle) : UiLanguage.tr("Building ") + UiLanguage.tr(cfg.shortTitle);
        final String tag = clang ? "Clang -O2" : "TinyCC";
        final String footer = clang
                ? "Built once on this device for best speed. You can leave the app: the notification tracks progress."
                : "Built once on this device. Your saves and settings are preserved.";
        final LauncherLook.BuildDialog bd = look.showBuildDialog(title, tag, footer, cfg.accentColor);
        final long start = System.currentTimeMillis();
        final boolean attach = clang && OptimizeService.running();  // (back in the app during a build: show it)
        if (!attach) {
            //noinspection ResultOfMethodCallIgnored
            module().delete();
            //noinspection ResultOfMethodCallIgnored
            new File(gameFiles(), "game/optimised.txt").delete();
        }
        if (clang && !attach) {
            if (Build.VERSION.SDK_INT >= 33) requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 3);
            OptimizeService.start(this, cfg);
        }
        final Runnable tick = new Runnable() {
            @Override
            public void run() {
                if (!bd.isShowing()) return;
                if (clang && !OptimizeService.running()) {
                    finishBuild(bd.dialog, OptimizeService.result == null || OptimizeService.result.isEmpty() ? null
                            : OptimizeService.result, OptimizeService.millis);
                    return;
                }
                final int p = clang ? OptimizeService.progress() : GameBuilder.progressSafe();
                final long secs = (System.currentTimeMillis() - start) / 1000;
                final String label = clang ? OptimizeService.stage
                        : (p < 20 ? "Recompiling your ROM\u2026"
                        : p < 95 ? "Compiling C modules\u2026" : "Linking game module\u2026");
                final int stageIdx = (label.startsWith("Recompil") || p < 20) ? 0 : (p < 95 ? 1 : 2);
                bd.update(stageIdx, label, p, secs);
                getWindow().getDecorView().postDelayed(this, 180);
            }
        };
        tick.run();
        if (clang) return;
        new Thread(() -> {
            final String error = GameBuilder.run(this, cfg, rom(), module(), true);
            if (error == null) GameBuilder.stamp(this, cfg);
            final long ms = System.currentTimeMillis() - start;
            BugReport.buildLog(this, cfg, UiLanguage.tr("TinyCC build ") + (error == null ? "done" : "failed: " + error) + " in " + ms + " ms");
            final String cache = error == null ? tccCacheLine() : null;
            if (cache != null) BugReport.buildLog(this, cfg, cache);
            runOnUiThread(() -> finishBuild(bd.dialog, error, ms));
        }).start();
    }

    private File prefsXmlFile() {
        return new File(getApplicationInfo().dataDir + "/shared_prefs", cfg.prefsName + ".xml");
    }

    private void exportSuiteBundle() {
        final Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("application/zip");
        i.putExtra(Intent.EXTRA_TITLE, cfg.gameId.isEmpty() ? "phantom-tracks-saves.zip" : cfg.gameId + "-saves.zip");
        startActivityForResult(i, EXPORT_SUITE_BUNDLE);
    }

    private void moveFromStandalone() {
        final String authority = SuiteImporter.findLegacyAuthority(this, cfg.legacyPackages);
        if (authority != null) {
            new Thread(() -> {
                final SuiteImporter.ImportResult res = SuiteImporter.importFromProvider(
                        this, authority, gameFiles(), prefsXmlFile());
                runOnUiThread(() -> {
                    refresh();
                    if (res.ok) {
                        look.dialog().setTitle(UiLanguage.tr("Migration complete")).setMessage(UiLanguage.tr(res.message))
                                .setPositiveButton(UiLanguage.tr("OK"), null).show();
                    } else if (res.keyMismatch) {
                        promptImportBundle(UiLanguage.korean() ? UiLanguage.tr(cfg.shortTitle) + " 단독판 앱의 서명 키가 다릅니다. 단독판 앱에서 통합판으로 내보내기를 눌러 .zip 파일을 저장한 뒤 여기에서 가져오세요." : "Your standalone " + UiLanguage.tr(cfg.shortTitle)
                                + " app uses a different signing key. In the standalone app, tap \"Move to suite\" "
                                + "to save a .zip bundle, then import it here.");
                    } else {
                        look.dialog().setTitle(UiLanguage.tr("Migration")).setMessage(UiLanguage.tr(res.message))
                                .setPositiveButton(UiLanguage.tr("OK"), null).show();
                    }
                });
            }).start();
            return;
        }
        promptImportBundle(UiLanguage.korean() ? UiLanguage.tr(cfg.shortTitle) + " 단독판 앱을 찾을 수 없습니다. 내보낸 저장 파일(.zip)이 있으면 여기에서 가져오세요." : "No standalone " + UiLanguage.tr(cfg.shortTitle) + " app was detected on this device. "
                + "If you exported a save bundle (.zip) from it, you can import it here.");
    }

    private void promptImportBundle(String message) {
        look.dialog().setTitle(UiLanguage.tr("Move from standalone app"))
                .setMessage(message)
                .setPositiveButton(UiLanguage.tr("Import .zip bundle\u2026"), (d, w) -> {
                    final Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    i.addCategory(Intent.CATEGORY_OPENABLE);
                    i.setType("*/*");
                    startActivityForResult(i, IMPORT_SUITE_BUNDLE);
                })
                .setNegativeButton(UiLanguage.tr("Cancel"), null).show();
    }

    private void uninstallGame() {
        final android.widget.CheckBox deleteSaves = new android.widget.CheckBox(this);
        deleteSaves.setText(UiLanguage.tr("Also delete saves and save states"));
        deleteSaves.setChecked(false);
        final int pad = look.dp(16);
        deleteSaves.setPadding(pad, pad / 2, pad, 0);
        look.dialog().setTitle(UiLanguage.korean() ? UiLanguage.tr(cfg.shortTitle) + " 삭제" : "Uninstall " + cfg.shortTitle)
                .setMessage(UiLanguage.tr("Removes the ROM and built game module for ") + UiLanguage.tr(cfg.shortTitle)
                        + UiLanguage.tr(". Saves and save states are kept unless checked below."))
                .setView(deleteSaves)
                .setPositiveButton(UiLanguage.tr("Uninstall"), (d, w) -> {
                    final File gf = gameFiles();
                    try { RegionSave.prepare(gf, rom()); }
                    catch (IOException e) { look.dialog().setMessage(e.getMessage()).setPositiveButton(UiLanguage.tr("OK"), null).show(); return; }
                    GameBuilder.deleteTree(new File(gf, "rom"));
                    GameBuilder.deleteTree(new File(gf, "game"));
                    GameBuilder.deleteTree(new File(gf, "opt"));
                    GameBuilder.deleteTree(new File(gf, "migrate"));
                    if (deleteSaves.isChecked()) {
                        GameBuilder.deleteTree(new File(gf, "saves"));
                        GameBuilder.deleteTree(new File(gf, "states"));
                    }
                    refresh();
                })
                .setNegativeButton(UiLanguage.tr("Cancel"), null).show();
    }

    // ---- Migrate (Migrate.java): a save state made with another ROM of the game ----

    private Migrate.Foreign migrating;  // the slot being migrated while the player selects its ROM
    private boolean migrationReady;     // its build is done and "Open slot" is asked (onResume keeps the build)

    private void migrate() {
        final java.util.List<Migrate.Foreign> states = Migrate.foreign(gameFiles(), rom());
        if (states.isEmpty()) return;
        final String[] items = new String[states.size()];
        for (int i = 0; i < items.length; i++) items[i] = UiLanguage.tr("Slot ") + states.get(i).slot + " (" + states.get(i).when + ")";
        look.dialog().setTitle(UiLanguage.tr("Migrate a save state"))
                .setItems(items, (d, which) -> migrateSlot(states.get(which)))
                .setNegativeButton(UiLanguage.tr("Back"), null).show();
    }

    private void migrateSlot(Migrate.Foreign f) {
        final File old = Migrate.romFor(gameFiles(), f.id, rom());
        if (old != null) {
            buildMigration(f, old);
            return;
        }
        migrating = f;
        look.dialog().setTitle(UiLanguage.tr("Slot ") + f.slot)
                .setMessage(UiLanguage.korean() ? f.slot + "번 슬롯을 저장할 때 사용한 ROM을 선택하세요. 예: " + cfg.migrateRomExample + ". 다음에 사용할 사본을 보관합니다." : "Select the ROM slot " + f.slot + " was made with (for example " + cfg.migrateRomExample
                        + "). A copy is kept for next time.")
                .setPositiveButton(UiLanguage.tr("Select ROM\u2026"), (d, w) -> pick(PICK_OLD_ROM))
                .setNegativeButton(UiLanguage.tr("Back"), null).show();
    }

    /** The ROM a migrating state was made with: kept in rom/previous/ when it is that one. Null when done. */
    private String importOldRom(Uri uri) throws IOException {
        final Migrate.Foreign f = migrating;
        if (f == null) return "Pick the save state again.";
        final File dir = Migrate.previousDir(gameFiles()), tmp = new File(dir, "picked.tmp");
        //noinspection ResultOfMethodCallIgnored
        dir.mkdirs();
        final String sha1 = copy(uri, tmp);
        if (Migrate.romId(tmp) != f.id) {
            //noinspection ResultOfMethodCallIgnored
            tmp.delete();
            return UiLanguage.korean() ? f.slot + "번 슬롯을 저장할 때 사용한 ROM이 아닙니다." : "That is not the ROM slot " + f.slot + " was made with.";
        }
        if (!tmp.renameTo(new File(dir, sha1 + ".nds"))) throw new IOException("cannot keep that ROM");
        return null;
    }

    /** Builds `old` beside the game (files/migrate/, the quick build), then opens the slot with it. */
    private void buildMigration(Migrate.Foreign f, File old) {
        if (!Migrate.gameCode(old).equals(Migrate.gameCode(rom()))) {
            look.dialog().setMessage(UiLanguage.korean() ? f.slot + "번 슬롯의 ROM 지역(" + Migrate.gameCode(old) + ")이 현재 ROM(" + Migrate.gameCode(rom()) + ")과 달라 저장 파일을 사용할 수 없습니다." : "Slot " + f.slot + " is from another region (" + Migrate.gameCode(old) + ", your ROM is "
                    + Migrate.gameCode(rom()) + "): its save would not be yours.").setPositiveButton(UiLanguage.tr("OK"), null).show();
            return;
        }
        if (building) return;
        building = true;
        final LauncherLook.BuildDialog bd = look.showBuildDialog(
                UiLanguage.tr("Building slot ") + f.slot + " ROM", "TinyCC",
                "Temporary quick build for save-state migration.", cfg.accentColor);
        final long start = System.currentTimeMillis();
        final Runnable tick = new Runnable() {
            @Override
            public void run() {
                if (!bd.isShowing()) return;
                final int p = GameBuilder.progressSafe();
                final long secs = (System.currentTimeMillis() - start) / 1000;
                final String label = p < 20 ? "Recompiling your ROM\u2026"
                        : p < 95 ? "Compiling (quick build)\u2026" : "Linking game module\u2026";
                final int stageIdx = p < 20 ? 0 : (p < 95 ? 1 : 2);
                bd.update(stageIdx, label, p, secs);
                getWindow().getDecorView().postDelayed(this, 180);
            }
        };
        tick.run();
        new Thread(() -> {
            final File module = Migrate.module(gameFiles(), cfg);
            GameBuilder.deleteTree(module.getParentFile());
            //noinspection ResultOfMethodCallIgnored
            module.getParentFile().mkdirs();
            final String error = GameBuilder.run(this, cfg, old, module, true);
            runOnUiThread(() -> {
                building = false;
                bd.dismiss();
                if (error != null) {
                    look.dialog().setMessage(error).setPositiveButton(UiLanguage.tr("OK"), null).show();
                    return;
                }
                // Continue's state carries the save it was made with: set aside, so it can't bring that save back.
                final String aside = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date());
                for (String ext : new String[] {"state", "png", "txt", "hdtext"}) {
                    final File r = resume(ext);
                    //noinspection ResultOfMethodCallIgnored
                    if (r.isFile()) r.renameTo(new File(r.getPath() + ".bak-" + aside));
                }
                migrationReady = true;
                look.dialog().setTitle(UiLanguage.tr("Slot ") + f.slot)
                        .setOnDismissListener(d -> migrationReady = false)
                        .setMessage(UiLanguage.korean() ? "이 ROM의 " + f.slot + "번 슬롯에서 게임을 시작합니다. 임시 빌드로 실행되어 느릴 수 있습니다. 게임에서 메뉴 > 저장을 선택하고 종료한 뒤 현재 ROM에서 게임 시작을 눌러 불러오세요." : "The game now opens at slot " + f.slot + " with that ROM (a quick build: it may run "
                                + "slower). Save in the game (Menu, Save), then quit. Your save file then has that "
                                + "progress, for your current ROM: load it with Play.")
                        .setPositiveButton(UiLanguage.tr("Open slot ") + f.slot, (d, w) -> launchGame(
                                new Intent(this, cfg.gameActivityClass).putExtra(NtrGameActivity.EXTRA_MIGRATE_SLOT, f.slot)
                                        .putExtra(NtrGameActivity.EXTRA_MIGRATE_ROM, old.getAbsolutePath())))
                        .setNegativeButton(UiLanguage.tr("Back"), null).show();
                refresh();
            });
        }).start();
    }

    private void finishBuild(AlertDialog dialog, String error, long ms) {
        building = false;
        dialog.dismiss();
        refresh();
        final String startAction = UiLanguage.tr(resume("state").isFile() ? "Press Resume or New / Start." : "Press Play.");
        new AlertDialog.Builder(this).setMessage(error == null
                        ? UiLanguage.tr("The game is ready (built in ") + (ms / 1000) + (UiLanguage.korean() ? "초). " : " s). ") + startAction
                        : error.startsWith("Built") ? error + "\n\nThe game is ready. " + startAction : error)
                .setPositiveButton(UiLanguage.tr("OK"), null)
                .setNeutralButton(error != null && !error.startsWith("Built") ? UiLanguage.tr("Report a bug") : null,
                        (d, w) -> BugReport.share(this, cfg))
                .show();
    }

    /** A shell APK's game: an arm64 ELF shared library. Which ROM it was built from is checked when the game starts. */
    private String importModule(Uri uri) throws IOException {
        final File dest = module(), tmp = new File(dest.getPath() + ".tmp");
        //noinspection ResultOfMethodCallIgnored
        dest.getParentFile().mkdirs();
        copy(uri, tmp);
        final byte[] h = new byte[20];
        try (InputStream in = new FileInputStream(tmp)) {
            if (in.read(h) != h.length) h[0] = 0;
        }
        // ELF magic, 64-bit (EI_CLASS 2), little-endian, shared object (e_type 3), AArch64 (e_machine 183).
        if (!(h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[4] == 2 && h[5] == 1 && h[16] == 3
                && (h[18] & 0xff) == 183 && h[19] == 0)) {
            //noinspection ResultOfMethodCallIgnored
            tmp.delete();
            return UiLanguage.korean() ? "PC에서 Android(arm64)용으로 빌드한 " + cfg.moduleLibName + " 파일을 선택하세요." : "That file is not a game module: choose the " + cfg.moduleLibName + " the PC build made for Android (arm64).";
        }
        if (dest.exists() && !dest.delete()) throw new IOException("cannot replace the game module");
        if (!tmp.renameTo(dest)) throw new IOException("cannot store the game module");
        GameBuilder.stamp(this, cfg);
        final String startAction = UiLanguage.tr(resume("state").isFile() ? "Press Resume or New / Start." : "Press Play.");
        return UiLanguage.tr("Game module ready (") + (dest.length() >> 20) + " MB). " + startAction;
    }

    /** Dev saves > Import .zip: copied to the cache, then read by the builder library (save_pack.cpp, as on PC);
     *  the saves land in files/games/<ph|st>/dev/saves for the Dev menu's Story saves. */
    private String importSavePack(Uri uri) throws IOException {
        // (the pack holds both games: it needs the suite's files/games/<ph|st>; a single-game app has no such folder)
        if (!GameRegistry.of(this).isSuite()) return "Dev saves: import them in the Phantom Tracks app.";
        final File zip = new File(getCacheDir(), "savepack.zip");
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(zip)) {
            if (in == null) throw new IOException("cannot open the .zip");
            final byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        }
        try {
            return GameBuilder.importSavePack(cfg, zip, gameFiles().getParentFile());
        } finally {
            //noinspection ResultOfMethodCallIgnored
            zip.delete();
        }
    }


    /** Player-supplied trophy icons (.zip of N.png / N_lock.png, flat or one trophy-icons/
     *  folder) into files/games/ph/trophy-icons. Nothing shipped or downloaded; strict names,
     *  PNG magic, caps, no traversal (basenames only, normalized unpadded). */
    private String importTrophyIcons(Uri uri) throws IOException {
        if (!"ph".equals(cfg.gameId)) return "Trophy icons are not available for this game.";
        final File dir = new File(gameFiles(), "trophy-icons");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("cannot create trophy-icons");
        int ok = 0, locked = 0, skipped = 0, entries = 0;
        try (InputStream in = getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("cannot open the .zip");
            final java.util.zip.ZipInputStream zip = new java.util.zip.ZipInputStream(in);
            java.util.zip.ZipEntry e;
            final byte[] buf = new byte[16384];
            while ((e = zip.getNextEntry()) != null) {
                if (e.isDirectory()) continue;
                if (++entries > 400) { skipped++; continue; }
                final String base = e.getName().replace('\\', '/');
                final String name = base.substring(base.lastIndexOf('/') + 1).toLowerCase(Locale.US);
                final java.util.regex.Matcher m = java.util.regex.Pattern
                        .compile("^(\\d{1,2})(_lock)?\\.png$").matcher(name);
                if (!m.matches()) { skipped++; continue; }
                final int n = Integer.parseInt(m.group(1));
                if (n < 1 || n > 67) { skipped++; continue; }
                final java.io.ByteArrayOutputStream data = new java.io.ByteArrayOutputStream();
                int r; boolean tooBig = false;
                while ((r = zip.read(buf)) > 0) {
                    if (data.size() + r > 512 * 1024) { tooBig = true; break; }
                    data.write(buf, 0, r);
                }
                final byte[] bytes = data.toByteArray();
                if (tooBig || bytes.length < 8 || (bytes[0] & 0xFF) != 0x89 || bytes[1] != 'P'
                        || bytes[2] != 'N' || bytes[3] != 'G') { skipped++; continue; }
                final android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
                o.inJustDecodeBounds = true;
                android.graphics.BitmapFactory.decodeByteArray(bytes, 0, bytes.length, o);
                if (o.outWidth <= 0 || o.outHeight <= 0 || o.outWidth > 512 || o.outHeight > 512) { skipped++; continue; }
                final boolean lock = m.group(2) != null;
                final File out = new File(dir, n + (lock ? "_lock.png" : ".png"));
                final File tmp = new File(dir, out.getName() + ".part");
                try (OutputStream os = new FileOutputStream(tmp)) { os.write(bytes); }
                if (out.exists() && !out.delete()) { tmp.delete(); skipped++; continue; }
                if (!tmp.renameTo(out)) { tmp.delete(); skipped++; continue; }
                ok++; if (lock) locked++;
            }
        }
        return UiLanguage.korean() ? "트로피 아이콘 " + ok + "개를 가져왔습니다. 미달성 " + locked + "개, 건너뜀 " + skipped + "개입니다." : "Imported " + ok + " trophy icons (" + locked + " locked), skipped " + skipped + ".";
    }

    private String importTestState(Uri uri) throws IOException {
        final File dir = new File(gameFiles(), "teststates");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("cannot create teststates folder");
        String name = "imported-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date()) + ".state";
        try (android.database.Cursor c = getContentResolver().query(uri, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                final int idx = c.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) {
                    final String dn = c.getString(idx);
                    if (dn != null && !dn.isEmpty()) {
                        name = dn.endsWith(".state") ? dn : (dn + ".state");
                    }
                }
            }
        }
        final File dst = new File(dir, name);
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(dst)) {
            if (in == null) throw new IOException("cannot open state");
            final byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        }
        return UiLanguage.tr("Imported test state: ") + dst.getName();
    }

    private String importRom(Uri uri) throws IOException {
        final File dest = rom(), tmp = new File(dest.getPath() + ".tmp");
        //noinspection ResultOfMethodCallIgnored
        dest.getParentFile().mkdirs();
        final String sha1 = copy(uri, tmp);
        if (cfg.isSupportedRom(sha1)) {
            RegionSave.prepare(gameFiles(), rom());
            RegionStates.prepare(gameFiles(), rom());
            if (dest.isFile()) Migrate.keepPrevious(gameFiles(), dest, sha1);  // (for Migrate)
            // Invalidate before publishing the ROM. If the launcher stops before
            // buildGame runs, it must never offer the previous region's binary.
            if (cfg.shell) {
                if (OptimizeService.running()) throw new IOException("Finish the current build before changing ROMs.");
                java.nio.file.Files.deleteIfExists(module().toPath());
            }
            java.nio.file.Files.move(tmp.toPath(), dest.toPath(),
                    java.nio.file.StandardCopyOption.ATOMIC_MOVE, java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            return "Game ROM ready. Press Play.";
        }
        //noinspection ResultOfMethodCallIgnored
        tmp.delete();
        return cfg.unsupportedRomMessage(sha1);
    }

    private String importSave(Uri uri) throws IOException {
        final File dest = save(), tmp = new File(dest.getPath() + ".tmp");
        //noinspection ResultOfMethodCallIgnored
        dest.getParentFile().mkdirs();
        copy(uri, tmp);
        if (tmp.length() != cfg.saveSize) {
            final long n = tmp.length();
            //noinspection ResultOfMethodCallIgnored
            tmp.delete();
            return UiLanguage.korean() ? "파일 크기가 " + n + "바이트입니다. " + UiLanguage.tr(cfg.shortTitle) + " 저장 파일(.sav)은 " + cfg.saveSize + "바이트여야 합니다." : "That save is " + n + " bytes; a " + UiLanguage.tr(cfg.shortTitle) + " save is " + cfg.saveSize + " bytes (melonDS's .sav).";
        }
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.US).format(new Date());
        RegionSave.importFile(tmp, dest, RegionStates.prepare(gameFiles(), rom()), stamp);
        return "Save imported (the previous one, if any, is kept as a backup).";
    }

    private String exportSave(Uri uri) throws IOException {
        final File current = save();
        if (!current.isFile()) return "There is no save yet.";
        try (InputStream in = new FileInputStream(current); OutputStream out = getContentResolver().openOutputStream(uri)) {
            if (out == null) throw new IOException("cannot write there");
            final byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        }
        return "Save exported.";
    }

    /** Copies a picked file to `to` and returns its SHA-1 (lowercase hex). */
    private String copy(Uri uri, File to) throws IOException {
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(to)) {
            if (in == null) throw new IOException("cannot open the file");
            final MessageDigest sha = MessageDigest.getInstance("SHA-1");
            final byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                sha.update(buf, 0, n);
            }
            final StringBuilder hex = new StringBuilder();
            for (byte b : sha.digest()) hex.append(String.format(Locale.US, "%02x", b));
            return hex.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
    }
}
