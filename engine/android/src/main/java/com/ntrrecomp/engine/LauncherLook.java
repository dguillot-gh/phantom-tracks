package com.ntrrecomp.engine;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Redesigned Phantom Tracks Android launcher UI: midnight slate + dynamic per-game accents,
 * adaptive landscape sidebar rail / portrait bottom nav, Hero view, unified Settings with
 * "Game < All games | PH | ST >" scope stepper, Advanced dev tools / test states, and 2-card About view.
 */
final class LauncherLook {
    static final int REQUEST_BACKGROUND = 41;
    private static final String BG_FILE = "launcher_bg.img";

    static final int BG = 0xFF0B0F17;
    static final int RAIL = 0xFF0E131D;
    static final int CARD = 0xFF131A27;
    static final int CARD_HOVER = 0xFF1A2334;
    static final int BORDER = 0xFF222E42;
    static final int TEXT = 0xFFF1F5F9;
    static final int MUTED = 0xFF94A3B8;
    static final int DIM = 0xFF475569;
    static final int INK = 0xFF0B0F17;
    static final int GOOD = 0xFF34D399;
    static final int WARN = 0xFFFBBF24;
    static final int ACCENT_ALL = 0xFF38BDF8;

    static final int PAGE_HERO = 0, PAGE_SETTINGS = 1, PAGE_ABOUT = 2, PAGE_CONTROLLER_MAP = 3, PAGE_WIZARD = 4;
    static final String[] CAT_NAMES = {"Display", "Graphics", "Controls", "Accessibility", "Gameplay", "Launcher", "Files",
            "Advanced"};
    static final int CAT_DISPLAY = 0, CAT_GRAPHICS = 1, CAT_CONTROLS = 2, CAT_ACCESSIBILITY = 3, CAT_GAME = 4,
            CAT_LAUNCHER = 5, CAT_FILES = 6, CAT_ADVANCED = 7;  // (up to CAT_GAME: with the "Settings for" row)

    interface Host {
        void onSelectGame(GameConfig g);
        void onContinue();
        void onStartGame();
        void onBuildGame();
        void onPickRom();
        void onPickModule();
        void onSaveFile();
        void onGameRom();
        void onMigrate();
        void onUninstall();
        void onMoveFromStandalone();
        void onExportSuiteBundle();
        void onAchievements();
        void onInstallUpdate();
        void onReportBug();
        void onOpenGitHub();
        void onViewLog();
        void onImportTestState();
        void onImportSavePack();
        void onImportTrophyIcons();
        void onLaunchTestState(File stateFile);
        void onRefresh();
    }

    static final class HeroState {
        boolean hasRom;
        boolean hasModule;
        boolean moduleStale;  // built by an older app install: selecting it rebuilds it
        boolean hasResume;
        String resumeTime;
        String romSummary;
        String romNote;  // PatchedRom.NOTE for a D-pad patched ROM
        int foreignMigrateCount;
        String updateAvailable;
        boolean showMoveFromStandalone;
        boolean showMoveToSuite;
        List<File> testStates = new ArrayList<>();
    }

    private final Activity a;
    private final GameRegistry registry;
    private GameConfig cfg;
    final FrameLayout root;
    int page = PAGE_HERO;
    int settingsCategory = CAT_DISPLAY;
    int settingsScope = 0;  // 0 = All games (shared), 1..N = games[i-1]
    private int settingsScrollY = 0;
    private int catScrollX = 0;
    private int selectedDsBtn = -1;
    private Host activeHost;
    private SplashView splash;
    private LauncherMusic music;
    // Hero art per game, each keyed by every file's path|mtime|size stamp: switching games
    // never shows the other game's picture, and a rewritten resume picture is never stale.
    private static final class Art { String key; Bitmap bitmap; boolean cont; }
    private final Map<String, Art> artByGame = new HashMap<>();
    private boolean artIsContinue;
    // Side-by-side picker animation survives the refresh a selection causes: the view is
    // rebuilt, the seam keeps travelling from where it actually was.
    private double pickerFrom = -1, pickerTo = -1;
    private long pickerStartMs;
    private boolean focusHomeActive;
    private final OnboardingModel.WizardSession wizard = new OnboardingModel.WizardSession();
    private int wizardReturnPage = PAGE_HERO;

    LauncherLook(Activity a, GameConfig cfg) {
        this.a = a;
        this.registry = GameRegistry.of(a);
        this.cfg = cfg;
        this.root = new FrameLayout(a);
        this.root.setBackgroundColor(BG);
    }

    void setGameConfig(GameConfig cfg) { this.cfg = cfg; }

    void setMusic(LauncherMusic music) { this.music = music; }

    private File filesDir() { return GameRegistry.filesDir(a, cfg); }

    int dp(float v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, a.getResources().getDisplayMetrics()));
    }

    @SuppressWarnings("deprecation")
    void hideSystemBars() {
        if (android.os.Build.VERSION.SDK_INT < 30) {
            a.getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            return;
        }
        WindowInsetsController c = a.getWindow().getInsetsController();
        if (c != null) {
            c.hide(WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }

    boolean onKey(KeyEvent e) {
        if (splash != null) return splash.onKey(e);  // fresh press skips, swallowed whole
        if (focusHomeActive && page == PAGE_HERO && activeHost != null
                && (e.getKeyCode() == KeyEvent.KEYCODE_DPAD_LEFT
                        || e.getKeyCode() == KeyEvent.KEYCODE_DPAD_RIGHT)) {
            // Picker home: Left is the first game, Right the second, no held repeat, no wrap.
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) {
                final int want = e.getKeyCode() == KeyEvent.KEYCODE_DPAD_LEFT ? 0 : 1;
                if (want < registry.games().size() && registry.games().get(want) != cfg)
                    activeHost.onSelectGame(registry.games().get(want));
            }
            return true;
        }
        if (page == PAGE_WIZARD && wizard.isActive()) {
            if (e.getKeyCode() == KeyEvent.KEYCODE_BACK || e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B) {
                if (e.getAction() == KeyEvent.ACTION_UP) handleBack();
                return true;
            }
            if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_L1 && e.getAction() == KeyEvent.ACTION_DOWN) {
                if (wizard.prevStep() && activeHost != null) activeHost.onRefresh();
                return true;
            }
            if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_R1 && e.getAction() == KeyEvent.ACTION_DOWN) {
                if (wizard.currentStep() < OnboardingModel.STEP_REVIEW && wizard.nextStep() && activeHost != null) {
                    activeHost.onRefresh();
                }
                return true;
            }
        }
        if (page == PAGE_CONTROLLER_MAP) {
            if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) {
                if (e.getAction() == KeyEvent.ACTION_UP) handleBack();
                return true;
            }
            if (selectedDsBtn >= 0 && e.getAction() == KeyEvent.ACTION_DOWN) {
                final String padBtn = PadMap.fromKeyCode(e.getKeyCode());
                if (padBtn != null) {
                    final SharedPreferences sp = ScopedPrefs.prefsForScope(a, registry, settingsScope);
                    final PadMap pm = PadMap.parse(sp.getString(PadMap.PREF, null));
                    pm.bind(selectedDsBtn, padBtn);
                    ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, pm.toString());
                    selectedDsBtn = -1;
                    if (activeHost != null) activeHost.onRefresh();
                    return true;
                }
            }
        }
        if (e.getKeyCode() != KeyEvent.KEYCODE_BUTTON_A) return false;
        View f = a.getCurrentFocus();
        if (f != null && e.getAction() == KeyEvent.ACTION_UP) f.performClick();
        return true;
    }

    void openWizard(boolean isRerun) {
        if (page != PAGE_WIZARD) wizardReturnPage = page;
        final OnboardingModel.Settings cur = ScopedPrefs.loadOnboardingSettings(a, registry, 0, cfg.gpuDefault);
        wizard.begin(cur, isRerun);
        page = PAGE_WIZARD;
        if (activeHost != null) activeHost.onRefresh();
    }

    boolean isWizardOpen() { return page == PAGE_WIZARD && wizard.isActive(); }

    private void finishWizardSave(Host host) {
        wizard.commitAndFinish();
        ScopedPrefs.saveOnboardingSettings(a, registry, 0, wizard.finalSettings());
        page = wizardReturnPage == PAGE_WIZARD ? PAGE_HERO : wizardReturnPage;
        if (host != null) host.onRefresh();
    }

    private void cancelWizard(Host host) {
        final boolean rerun = wizard.isRerun();
        wizard.cancel();
        if (!rerun) {
            ScopedPrefs.saveOnboardingSettings(a, registry, 0, wizard.finalSettings());
        }
        page = wizardReturnPage == PAGE_WIZARD ? PAGE_HERO : wizardReturnPage;
        if (host != null) host.onRefresh();
    }

    boolean handleBack() {
        if (page == PAGE_WIZARD && wizard.isActive()) {
            if (wizard.prevStep()) {
                if (activeHost != null) activeHost.onRefresh();
            } else {
                cancelWizard(activeHost);
            }
            return true;
        }
        if (page == PAGE_HERO) return false;
        if (page == PAGE_SETTINGS || page == PAGE_ABOUT) {
            page = PAGE_HERO;  // cfg still holds the last selected game
        } else if (selectedDsBtn >= 0) {
            selectedDsBtn = -1;
        } else {
            page = PAGE_SETTINGS;
            settingsCategory = CAT_CONTROLS;
        }
        if (activeHost != null) activeHost.onRefresh();
        return true;
    }

    private boolean isLandscape() {
        android.util.DisplayMetrics m = a.getResources().getDisplayMetrics();
        return m.widthPixels > m.heightPixels;
    }

    private int activeAccent() {
        if ((page == PAGE_SETTINGS || page == PAGE_CONTROLLER_MAP) && registry.isSuite() && settingsCategory <= CAT_GAME) {
            if (settingsScope == 0) return ACCENT_ALL;
            return registry.games().get(Math.max(0, Math.min(registry.games().size() - 1, settingsScope - 1))).accentColor;
        }
        return cfg.accentColor;
    }

    void render(HeroState hs, Host host) {
        this.activeHost = host;
        root.removeAllViews();
        final int accent = activeAccent();
        final boolean landscape = isLandscape();

        focusHomeActive = page == PAGE_HERO && LauncherUx.focusLayout(uxPrefs().getInt(LauncherUx.KEY_LAYOUT, 0),
                registry.isSuite(), registry.games().size());
        // Side by side is a landscape composition, so the launcher holds landscape while
        // that layout is chosen; Original restores normal orientation. Launcher only:
        // the game activity keeps its own portrait/landscape choice untouched.
        final boolean sideBySide = LauncherUx.focusLayout(uxPrefs().getInt(LauncherUx.KEY_LAYOUT, 0),
                registry.isSuite(), registry.games().size());
        final int wantOrientation = sideBySide
                ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
        if (a.getRequestedOrientation() != wantOrientation) a.setRequestedOrientation(wantOrientation);
        if (page == PAGE_WIZARD && wizard.isActive()) {
            root.addView(buildWizard(accent, host, landscape), new FrameLayout.LayoutParams(-1, -1));
            if (splash != null) root.addView(splash, new FrameLayout.LayoutParams(-1, -1));
            return;
        }
        if (focusHomeActive) {
            root.addView(buildFocusHome(hs, accent, host, landscape), new FrameLayout.LayoutParams(-1, -1));
            if (splash != null) root.addView(splash, new FrameLayout.LayoutParams(-1, -1));
            return;
        }
        final LinearLayout shell = new LinearLayout(a);
        shell.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        shell.setBackgroundColor(BG);

        if (landscape) {
            shell.addView(buildSidebar(accent, host), new LinearLayout.LayoutParams(dp(206), -1));
            final FrameLayout content = new FrameLayout(a);
            content.addView(buildMainPane(hs, accent, host, true), new FrameLayout.LayoutParams(-1, -1));
            shell.addView(content, new LinearLayout.LayoutParams(0, -1, 1));
        } else {
            shell.addView(buildPortraitTopBar(accent, host), new LinearLayout.LayoutParams(-1, ViewGroup.LayoutParams.WRAP_CONTENT));
            final FrameLayout content = new FrameLayout(a);
            content.addView(buildMainPane(hs, accent, host, false), new FrameLayout.LayoutParams(-1, -1));
            shell.addView(content, new LinearLayout.LayoutParams(-1, 0, 1));
            shell.addView(buildPortraitBottomNav(accent, host), new LinearLayout.LayoutParams(-1, ViewGroup.LayoutParams.WRAP_CONTENT));
        }

        root.addView(shell, new FrameLayout.LayoutParams(-1, -1));
        if (splash != null) root.addView(splash, new FrameLayout.LayoutParams(-1, -1));  // refresh keeps the intro on top
    }

    private SharedPreferences uxPrefs() { return a.getSharedPreferences(LauncherUx.PREFS, Context.MODE_PRIVATE); }

    /** The intro, every time the launcher opens (or Replay): an overlay over the composed
     *  launcher, never before a benchmark or continue relaunch, never on rotation, restore or
     *  return from a game. splash_seen is retired and is neither read nor written. */
    void maybeShowSplash(boolean bench, boolean relaunch, boolean replay, boolean freshOpen) {
        if (splash != null || !LauncherUx.shouldShowSplash(freshOpen, bench, relaunch, replay)) return;
        boolean reduced = uxPrefs().getBoolean(LauncherUx.KEY_SPLASH_FADE, false);
        try {  // system animations off counts as reduced motion too
            reduced |= android.provider.Settings.Global.getFloat(a.getContentResolver(),
                    android.provider.Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f;
        } catch (RuntimeException ignored) {}
        splash = new SplashView(a, reduced, () -> {
            root.removeView(splash);
            splash = null;
        });
        root.addView(splash, new FrameLayout.LayoutParams(-1, -1));
        splash.requestFocus();
    }

    // ---- Navigation Chrome ------------------------------------------------------------------------------------------

    private View buildSidebar(int accent, Host host) {
        final LinearLayout rail = new LinearLayout(a);
        rail.setOrientation(LinearLayout.VERTICAL);
        rail.setBackgroundColor(RAIL);
        rail.setPadding(dp(12), dp(14), dp(12), dp(12));

        final TextView brand = text("Phantom Tracks", 15, TEXT, true);
        brand.setPadding(dp(6), dp(2), dp(6), dp(12));
        rail.addView(brand);

        if (registry.isSuite()) {
            final TextView hdr = text("GAMES", 10, DIM, true);
            hdr.setPadding(dp(6), dp(4), dp(6), dp(6));
            rail.addView(hdr);
            for (GameConfig g : registry.games()) {
                final File gf = GameRegistry.filesDir(a, g);
                final boolean hasRom = new File(gf, g.romRelPath).isFile();
                final boolean hasMod = !g.shell || new File(gf, "game/" + g.moduleLibName).isFile();
                final boolean active = (page == PAGE_HERO && g == cfg);
                final int st = LauncherUx.gameStatus(hasRom, hasMod, GameBuilder.moduleStale(a, g));
                final String status = LauncherUx.gameStatusLabel(st);
                final int dotColor = st == LauncherUx.STATUS_READY ? GOOD
                        : st == LauncherUx.STATUS_ROM_REQUIRED ? DIM : WARN;
                rail.addView(navItem(g.shortTitle, status, active, g.accentColor, dotColor, g.gameId, () -> {
                    page = PAGE_HERO;
                    host.onSelectGame(g);
                }));
            }
        } else {
            rail.addView(navItem(cfg.shortTitle, null, page == PAGE_HERO, cfg.accentColor, 0, () -> {
                page = PAGE_HERO;
                host.onRefresh();
            }));
        }

        final View spacer = new View(a);
        rail.addView(spacer, new LinearLayout.LayoutParams(-1, 0, 1));

        rail.addView(navItem("Settings", null, page == PAGE_SETTINGS || page == PAGE_CONTROLLER_MAP, accent, 0, () -> {
            selectedDsBtn = -1;
            page = PAGE_SETTINGS;
            host.onRefresh();
        }));
        rail.addView(navItem("About", null, page == PAGE_ABOUT, accent, 0, () -> {
            page = PAGE_ABOUT;
            host.onRefresh();
        }));

        // (GitHub and Report a bug live in About, one home each)
        return rail;
    }

    private View buildPortraitTopBar(int accent, Host host) {
        final LinearLayout bar = new LinearLayout(a);
        bar.setOrientation(LinearLayout.VERTICAL);
        bar.setBackgroundColor(RAIL);
        bar.setPadding(dp(14), dp(12), dp(14), dp(8));

        final TextView brand = text("Phantom Tracks", 16, TEXT, true);
        bar.addView(brand);

        if (registry.isSuite()) {
            final LinearLayout pills = new LinearLayout(a);
            pills.setOrientation(LinearLayout.HORIZONTAL);
            pills.setPadding(0, dp(8), 0, 0);
            for (GameConfig g : registry.games()) {
                final boolean sel = (g == cfg && page == PAGE_HERO);
                final TextView p = chipView(g.shortTitle, sel, g.accentColor, () -> {
                    page = PAGE_HERO;
                    host.onSelectGame(g);
                });
                final LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(34), 1);
                lp.setMargins(0, 0, dp(6), 0);
                pills.addView(p, lp);
            }
            bar.addView(pills);
        }
        return bar;
    }

    private View buildPortraitBottomNav(int accent, Host host) {
        final LinearLayout nav = new LinearLayout(a);
        nav.setOrientation(LinearLayout.HORIZONTAL);
        nav.setBackgroundColor(RAIL);
        nav.setPadding(dp(8), dp(6), dp(8), dp(8));

        final String[] labels = {"Games", "Settings", "About"};
        for (int i = 0; i < 3; i++) {
            final int pIdx = i;
            final boolean sel = (page == pIdx) || (pIdx == PAGE_SETTINGS && page == PAGE_CONTROLLER_MAP);
            final TextView btn = chipView(labels[i], sel, accent, () -> {
                selectedDsBtn = -1;
                page = pIdx;
                host.onRefresh();
            });
            final LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(38), 1);
            lp.setMargins(dp(4), 0, dp(4), 0);
            nav.addView(btn, lp);
        }
        return nav;
    }

    private View navItem(String title, String sub, boolean active, int accent, int dotColor, Runnable onClick) {
        return navItem(title, sub, active, accent, dotColor, null, onClick);
    }

    private View navItem(String title, String sub, boolean active, int accent, int dotColor,
                         String gameId, Runnable onClick) {
        final LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setFocusable(true);
        row.setClickable(true);
        row.setPadding(dp(8), dp(8), dp(10), dp(8));
        row.setBackground(pillDrawable(active ? CARD : Color.TRANSPARENT, active ? BORDER : Color.TRANSPARENT, 8));
        final LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-1, -2);
        rlp.setMargins(0, 0, 0, dp(4));
        row.setLayoutParams(rlp);

        final View bar = new View(a);
        bar.setBackgroundColor(active ? accent : Color.TRANSPARENT);
        row.addView(bar, new LinearLayout.LayoutParams(dp(3), dp(24)));
        if (gameId != null) {
            // Original per-game icon (icon_ph/icon_st, shape-drawn, no game artwork).
            final int iconId = a.getResources().getIdentifier("icon_" + gameId, "drawable", a.getPackageName());
            if (iconId != 0) {
                final ImageView icon = new ImageView(a);
                icon.setImageResource(iconId);
                icon.setScaleType(ImageView.ScaleType.CENTER_CROP);
                final LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(dp(30), dp(30));
                ilp.setMargins(dp(7), 0, 0, 0);
                row.addView(icon, ilp);
            }
        }

        final LinearLayout col = new LinearLayout(a);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(dp(8), 0, dp(4), 0);
        col.addView(text(title, 13, active ? TEXT : MUTED, active));
        if (sub != null) {
            final TextView s = text(sub, 10, dotColor != 0 ? dotColor : DIM, false);
            col.addView(s);
        }
        row.addView(col, new LinearLayout.LayoutParams(0, -2, 1));
        row.setOnClickListener(v -> onClick.run());
        return row;
    }

    private View footerLink(String label, Runnable onClick) {
        final TextView t = text(label, 11, MUTED, false);
        t.setGravity(Gravity.CENTER);
        t.setPadding(dp(4), dp(8), dp(4), dp(8));
        t.setFocusable(true);
        t.setClickable(true);
        t.setOnClickListener(v -> onClick.run());
        return t;
    }

    // ---- Main Pane Router -------------------------------------------------------------------------------------------

    private View buildMainPane(HeroState hs, int accent, Host host, boolean landscape) {
        if (page == PAGE_HERO) return buildHero(hs, accent, host, landscape);
        if (page == PAGE_SETTINGS) return buildSettings(hs, accent, host, landscape);
        if (page == PAGE_CONTROLLER_MAP) return buildControllerMap(accent, host, landscape);
        return buildAbout(accent, host, landscape);
    }

    // ---- Hero View --------------------------------------------------------------------------------------------------

    private View buildHero(HeroState hs, int accent, Host host, boolean landscape) {
        final FrameLayout hero = new FrameLayout(a);
        final GradientDrawable bgGrad = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {blendAlpha(accent, BG, 0x26), BG, BG});
        hero.setBackground(bgGrad);

        final ScrollView scroll = new ScrollView(a);
        final LinearLayout body = new LinearLayout(a);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(22), dp(18), dp(22), dp(20));

        if (hs.updateAvailable != null) {
            final TextView upd = chipView("Update " + hs.updateAvailable + " available — Tap to install", true, accent,
                    host::onInstallUpdate);
            upd.setPadding(dp(12), dp(8), dp(12), dp(8));
            final LinearLayout.LayoutParams ulp = new LinearLayout.LayoutParams(-2, -2);
            ulp.gravity = Gravity.END;
            ulp.setMargins(0, 0, 0, dp(10));
            body.addView(upd, ulp);
        }

        // Art, whole and at its own aspect, never centre-cropped into a fixed height: the
        // scene keeps its moon, ship and rails at any window shape, and a continue picture is
        // the contained 4:3 screen where you left off, not a faded smear behind the buttons.
        final Bitmap cover = loadCoverOrBackground();
        if (cover != null) {
            final ImageView iv = new ImageView(a);
            iv.setImageBitmap(cover);
            iv.setScaleType(ImageView.ScaleType.FIT_CENTER);
            iv.setBackground(pillDrawable(CARD, BORDER, 12));
            iv.setClipToOutline(true);
            final int radius = dp(12);
            iv.setOutlineProvider(new android.view.ViewOutlineProvider() {
                @Override public void getOutline(View v, android.graphics.Outline o) {
                    o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), radius);
                }
            });
            final int availW = Math.max(dp(160), a.getResources().getDisplayMetrics().widthPixels
                    - (landscape ? dp(206) : 0) - dp(44));
            final int[] size = LauncherUx.contain(cover.getWidth(), cover.getHeight(),
                    availW, dp(landscape ? 250 : 280));
            final LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(size[0], size[1]);
            ilp.gravity = Gravity.CENTER_HORIZONTAL;
            ilp.setMargins(0, dp(4), 0, dp(6));
            body.addView(iv, ilp);
            if (artIsContinue) {
                final TextView tag = text("Where you left off", 11, MUTED, true);
                tag.setGravity(Gravity.CENTER);
                tag.setPadding(0, 0, 0, dp(8));
                body.addView(tag);
            }
        }

        // Status pill
        final int status = LauncherUx.gameStatus(hs.hasRom, hs.hasModule, hs.moduleStale);
        final String statusTxt = LauncherUx.gameStatusLabel(status);
        final int statusCol = status == LauncherUx.STATUS_READY ? GOOD
                : status == LauncherUx.STATUS_ROM_REQUIRED ? MUTED : WARN;
        final TextView pill = text("  \u2022  " + statusTxt + "  ", 11, statusCol, true);
        pill.setPadding(dp(8), dp(4), dp(8), dp(4));
        pill.setBackground(pillDrawable(CARD, BORDER, 12));
        final LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(-2, -2);
        plp.setMargins(0, 0, 0, dp(8));
        if (!landscape) body.addView(pill, plp);  // sidebar already says it in landscape

        body.addView(text(cfg.shortTitle, 24, TEXT, true));
        if (cfg.subtitle != null && !cfg.subtitle.isEmpty()) {
            final TextView sub = text(cfg.subtitle, 13, MUTED, false);
            sub.setPadding(0, dp(4), 0, dp(10));
            body.addView(sub);
        }
        final String foot = hs.hasResume ? ("Resume point " + hs.resumeTime)
                : (hs.romSummary != null ? hs.romSummary : "Choose your own .nds ROM to get started.");
        final boolean hasNote = hs.romNote != null && !hs.romNote.isEmpty();
        final TextView footTv = text(foot, 11.5f, DIM, false);
        footTv.setPadding(0, 0, 0, dp(hasNote ? 4 : 16));
        body.addView(footTv);
        if (hasNote) {
            final TextView noteTv = text(hs.romNote, 11.5f, WARN, false);
            noteTv.setPadding(0, 0, 0, dp(16));
            body.addView(noteTv);
        }

        // Action buttons
        final LinearLayout actions = new LinearLayout(a);
        actions.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);

        if (!hs.hasRom) {
            addCta(actions, "Choose ROM (.nds)\u2026", true, accent, landscape, host::onPickRom);
            if (hs.showMoveFromStandalone && hs.hasRom) {
                addCta(actions, "Move from standalone", false, accent, landscape, host::onMoveFromStandalone);
            }
        } else if (cfg.shell && !hs.hasModule) {
            addCta(actions, "Build the game", true, accent, landscape, host::onBuildGame);
            addCta(actions, "Use PC module\u2026", false, accent, landscape, host::onPickModule);
        } else if (hs.hasResume) {
            addCta(actions, "Resume", true, accent, landscape, host::onContinue);
            addCta(actions, "New / Start", false, accent, landscape, host::onStartGame);
        } else {
            addCta(actions, "Play", true, accent, landscape, host::onStartGame);
        }
        body.addView(actions);

        if (hs.foreignMigrateCount > 0) {
            final TextView mig = chipView("Migrate " + hs.foreignMigrateCount + " state(s) from another ROM", false,
                    accent, host::onMigrate);
            final LinearLayout.LayoutParams mlp = new LinearLayout.LayoutParams(-1, dp(40));
            mlp.setMargins(0, dp(10), 0, 0);
            body.addView(mig, mlp);
        }

        scroll.addView(body);
        hero.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
        return hero;
    }


    /** Side by side, a two-game picker: full-bleed scenes split by a slanted gold
     *  seam, the chosen game wider and bright, the other dimmed, the seam travelling in
     *  0.28 s when focus changes. A per-game continue picture replaces that game's scene,
     *  darker under the titles, Tap the other game or press Left and
     *  Right to choose it (music and sounds follow through the real selection route); the
     *  actions below are the chosen game's real Android routes, so a tap on the chosen
     *  scene never launches anything by accident. */
    private View buildFocusHome(HeroState hs, int accent, Host host, boolean landscape) {
        final int target = Math.max(0, registry.games().indexOf(cfg));
        final long now = android.os.SystemClock.uptimeMillis();
        boolean reduced = uxPrefs().getBoolean(LauncherUx.KEY_SPLASH_FADE, false);
        try {
            reduced |= android.provider.Settings.Global.getFloat(a.getContentResolver(),
                    android.provider.Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f;
        } catch (RuntimeException ignored) {}
        if (pickerTo < 0 || reduced) {
            pickerFrom = pickerTo = target;
            pickerStartMs = now;
        } else if (target != (int) pickerTo) {
            pickerFrom = LauncherUx.pickerRaw(pickerFrom, pickerTo, now - pickerStartMs, false);
            pickerTo = target;
            pickerStartMs = now;
        }
        final LinearLayout body = new LinearLayout(a);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setBackgroundColor(0xFF080C18);
        final FrameLayout stage = new FrameLayout(a);
        stage.addView(new PickerView(host, landscape, reduced), new FrameLayout.LayoutParams(-1, -1));
        final LinearLayout header = new LinearLayout(a);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(14), dp(10), dp(14), dp(10));
        header.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1));
        if (hs.updateAvailable != null) header.addView(chipView("Update", true, accent, host::onInstallUpdate));
        header.addView(chipView("Settings", false, accent, () -> { page = PAGE_SETTINGS; host.onRefresh(); }));
        header.addView(chipView("About", false, accent, () -> { page = PAGE_ABOUT; host.onRefresh(); }));
        final FrameLayout.LayoutParams hlp = new FrameLayout.LayoutParams(-1, -2);
        hlp.gravity = Gravity.TOP;
        stage.addView(header, hlp);
        body.addView(stage, new LinearLayout.LayoutParams(-1, 0, 1));
        final LinearLayout bar = new LinearLayout(a);
        bar.setOrientation(LinearLayout.VERTICAL);
        bar.setPadding(dp(16), dp(8), dp(16), dp(12));
        if (hs.hasResume) bar.addView(text("Resume point " + hs.resumeTime, 12, MUTED, true));
        final LinearLayout actions = new LinearLayout(a);
        actions.setOrientation(LinearLayout.HORIZONTAL); actions.setPadding(0, dp(6), 0, 0);
        if (!hs.hasRom) addCta(actions, "Choose ROM (.nds)\u2026", true, accent, true, host::onPickRom);
        else if (cfg.shell && !hs.hasModule) {
            addCta(actions, "Build the game", true, accent, true, host::onBuildGame);
            addCta(actions, "Use PC module\u2026", false, accent, true, host::onPickModule);
        } else if (hs.hasResume) {
            addCta(actions, "Resume", true, accent, true, host::onContinue);
            addCta(actions, "New / Start", false, accent, true, host::onStartGame);
        } else addCta(actions, "Play", true, accent, true, host::onStartGame);
        bar.addView(actions);
        body.addView(bar);
        return body;
    }

    /** The two scenes and the seam, drawn as one composition so the slant, the dimming and
     *  the travel are one composition rather than two Android panels swapping weights. */
    private final class PickerView extends View {
        private final Host host;
        private final boolean landscape, reduced;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final Art[] arts = new Art[2];
        private final String[] status = new String[2];
        private final int[] statusColour = new int[2];
        private int downSide = -1;

        PickerView(Host host, boolean landscape, boolean reduced) {
            super(a);
            this.host = host;
            this.landscape = landscape;
            this.reduced = reduced;
            setContentDescription("Choose a game");
            // Art and status once, not file stats on every animation frame.
            for (int i = 0; i < 2 && i < registry.games().size(); i++) {
                final GameConfig g = registry.games().get(i);
                arts[i] = loadArt(g);
                final File gf = GameRegistry.filesDir(a, g);
                final boolean hasRom = new File(gf, g.romRelPath).isFile();
                final boolean hasMod = !g.shell || new File(gf, "game/" + g.moduleLibName).isFile();
                final int st = LauncherUx.gameStatus(hasRom, hasMod, GameBuilder.moduleStale(a, g));
                status[i] = LauncherUx.gameStatusLabel(st);
                statusColour[i] = st == LauncherUx.STATUS_READY ? 0xFF96E2AA
                        : st == LauncherUx.STATUS_ROM_REQUIRED ? 0xFFFFAA92 : 0xFFFFE2A0;
            }
        }

        private double raw() {
            return LauncherUx.pickerRaw(pickerFrom, pickerTo,
                    android.os.SystemClock.uptimeMillis() - pickerStartMs, reduced);
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            if (getWidth() <= 0 || getHeight() <= 0) return false;
            final double seam = LauncherUx.pickerSeamAt(raw(), landscape,
                    e.getY() / (double) getHeight(), getWidth() / (double) getHeight());
            final int side = LauncherUx.pickerHit(e.getX() / (double) getWidth(), seam);
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: downSide = side; return true;
                case MotionEvent.ACTION_MOVE: if (side != downSide) downSide = -1; return true;
                case MotionEvent.ACTION_UP:
                    // Down and up on the same game, ; sliding off cancels.
                    if (side == downSide && side < registry.games().size()
                            && registry.games().get(side) != cfg) {
                        page = PAGE_HERO;
                        host.onSelectGame(registry.games().get(side));
                    }
                    downSide = -1;
                    return true;
                default: downSide = -1; return true;
            }
        }

        @Override protected void onDraw(Canvas c) {
            final int w = getWidth(), h = getHeight();
            if (w <= 0 || h <= 0) return;
            final double raw = raw();
            if (!reduced && android.os.SystemClock.uptimeMillis() - pickerStartMs < LauncherUx.PICKER_MS)
                postInvalidateOnAnimation();
            final double aspect = w / (double) h;
            final float seamTop = (float) (LauncherUx.pickerSeamAt(raw, landscape, 0, aspect) * w);
            final float seamBot = (float) (LauncherUx.pickerSeamAt(raw, landscape, 1, aspect) * w);
            final float seamMid = (seamTop + seamBot) / 2f;
            c.drawColor(0xFF080C18);
            for (int i = 0; i < 2 && i < registry.games().size(); i++) {
                final GameConfig g = registry.games().get(i);
                final Art art = arts[i];
                final double on = LauncherUx.pickerOn(raw, i);
                final Path clip = new Path();
                if (i == 0) {
                    clip.moveTo(0, 0); clip.lineTo(seamTop, 0);
                    clip.lineTo(seamBot, h); clip.lineTo(0, h);
                } else {
                    clip.moveTo(seamTop, 0); clip.lineTo(w, 0);
                    clip.lineTo(w, h); clip.lineTo(seamBot, h);
                }
                clip.close();
                final float centre = i == 0 ? seamMid / 2f : (seamMid + w) / 2f;
                c.save();
                c.clipPath(clip);
                if (art.bitmap != null) {
                    // Fixed scale for the whole travel, centred on the moving side: the scene
                    // is revealed by the seam, never zoomed in and out by it.
                    final Bitmap b = art.bitmap;
                    final float scale = Math.max(h / (float) b.getHeight(),
                            w * .80f / b.getWidth());
                    final float bw = b.getWidth() * scale, bh = b.getHeight() * scale;
                    paint.setAlpha(255);
                    c.drawBitmap(b, null, new RectF(centre - bw / 2f, (h - bh) / 2f,
                            centre + bw / 2f, (h + bh) / 2f), paint);
                } else {
                    paint.setColor(g.accentColor);
                    c.drawRect(0, 0, w, h, paint);
                }
                paint.setColor(0xFF080C18);
                paint.setAlpha((int) Math.round(255 * (1 - LauncherUx.pickerLight(on, art.cont))));
                c.drawRect(0, 0, w, h, paint);
                // A soft glow on the chosen side, without a battery-hungry
                // breathing redraw loop on a phone.
                if (on > .5) {
                    final float r = Math.min(w, h) * .30f;
                    paint.setShader(new android.graphics.RadialGradient(centre, h * .42f, r,
                            Color.argb((int) (70 * (on * 2 - 1)), 255, 226, 150),
                            Color.TRANSPARENT, Shader.TileMode.CLAMP));
                    c.drawCircle(centre, h * .42f, r, paint);
                    paint.setShader(null);
                }
                c.restore();
            }
            // Ink shade along the bottom, then the 5 px gold seam over both scenes.
            paint.setAlpha(255);
            paint.setShader(new LinearGradient(0, h * .72f, 0, h, Color.TRANSPARENT,
                    Color.argb(200, 8, 12, 24), Shader.TileMode.CLAMP));
            c.drawRect(0, h * .72f, w, h, paint);
            paint.setShader(null);
            paint.setColor(0xFFFFE2A0);
            paint.setStrokeWidth(Math.max(dp(2), h * 5f / 720f));
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStyle(Paint.Style.STROKE);
            c.drawLine(seamTop, 0, seamBot, h, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setStrokeWidth(0);
            for (int i = 0; i < 2 && i < registry.games().size(); i++) {
                final GameConfig g = registry.games().get(i);
                final double on = LauncherUx.pickerOn(raw, i);
                final float centre = i == 0 ? seamMid / 2f : (seamMid + w) / 2f;
                final float sideW = i == 0 ? seamMid : w - seamMid;
                if (sideW < dp(56)) continue;
                paint.setTypeface(Typeface.create(Typeface.SERIF, Typeface.BOLD));
                paint.setTextAlign(Paint.Align.CENTER);
                float size = (float) ((landscape ? h * .078f : h * .042f) * (.72 + .28 * on));
                paint.setTextSize(size);
                final float measured = paint.measureText(g.shortTitle);
                final float room = sideW - dp(18);
                if (measured > room && measured > 0) {
                    size *= room / measured;
                    paint.setTextSize(size);
                }
                final float y = h - dp(landscape ? 44 : 52);
                paint.setShadowLayer(dp(5), 0, dp(2), Color.argb(220, 2, 6, 16));
                paint.setColor(0xFFF7F8F6);
                paint.setAlpha((int) Math.round(255 * (.6 + .4 * on)));
                c.drawText(g.shortTitle, centre, y, paint);
                paint.clearShadowLayer();
                if (on > .35 && status[i] != null) {
                    paint.setTypeface(Typeface.DEFAULT_BOLD);
                    paint.setTextSize(dp(12));
                    paint.setColor(statusColour[i]);
                    paint.setAlpha((int) Math.round(255 * LauncherUx.clamp01(on * 3 - 1)));
                    c.drawText(status[i], centre, y + dp(22), paint);
                }
                paint.setAlpha(255);
            }
        }
    }

    private void addCta(LinearLayout parent, String label, boolean primary, int accent, boolean landscape, Runnable onClick) {
        final TextView btn = text(label, 14, primary ? INK : TEXT, true);
        btn.setGravity(Gravity.CENTER);
        btn.setPadding(dp(18), dp(12), dp(18), dp(12));
        btn.setBackground(pillDrawable(primary ? accent : CARD, primary ? accent : BORDER, 10));
        btn.setFocusable(true);
        btn.setClickable(true);
        btn.setOnClickListener(v -> onClick.run());
        final LinearLayout.LayoutParams lp = landscape
                ? new LinearLayout.LayoutParams(0, dp(46), 1)
                : new LinearLayout.LayoutParams(-1, dp(46));
        lp.setMargins(0, 0, landscape ? dp(10) : 0, landscape ? 0 : dp(8));
        parent.addView(btn, lp);
    }

    // ---- Unified Settings View --------------------------------------------------------------------------------------

    private View buildSettings(HeroState hs, int accent, Host host, boolean landscape) {
        final LinearLayout wrap = new LinearLayout(a);
        wrap.setOrientation(LinearLayout.VERTICAL);
        wrap.setPadding(dp(18), dp(14), dp(18), dp(12));

        final LinearLayout titleRow = new LinearLayout(a);
        titleRow.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        titleRow.setGravity(landscape ? Gravity.CENTER_VERTICAL : Gravity.START);
        final TextView titleTv = text("Settings", 20, TEXT, true);
        titleRow.addView(titleTv, landscape ? new LinearLayout.LayoutParams(0, -2, 1)
                : new LinearLayout.LayoutParams(-1, -2));
        final OnboardingModel.Settings curOb = ScopedPrefs.loadOnboardingSettings(a, registry, settingsScope, cfg.gpuDefault);
        final OnboardingModel.RaStatus raStatus = OnboardingModel.evaluateRaStatus(curOb);
        final int raColor = raStatus.hardcoreEligible ? GOOD : WARN;
        final TextView raPill = text("  \u2022  " + raStatus.shortBadge() + "  ", 11, raColor, true);
        raPill.setPadding(dp(8), dp(4), dp(8), dp(4));
        raPill.setBackground(pillDrawable(CARD, raColor, 12));
        final LinearLayout.LayoutParams rplp = new LinearLayout.LayoutParams(-2, -2);
        if (!landscape) rplp.setMargins(0, dp(4), 0, dp(2));
        titleRow.addView(raPill, rplp);
        wrap.addView(titleRow);

        final String scopeName = scopeLabel();
        final TextView sub = text((settingsCategory <= CAT_GAME ? "Settings for " + scopeName + ". "
                : settingsCategory == CAT_LAUNCHER ? "The launcher itself, and " + cfg.shortTitle + " where a row says so. "
                : cfg.shortTitle + ", the game chosen on the home screen. ")
                + "Changes save automatically.", 12, MUTED, false);
        sub.setPadding(0, dp(2), 0, dp(10));
        wrap.addView(sub);

        // Category selector row
        final android.widget.HorizontalScrollView catScroll = new android.widget.HorizontalScrollView(a);
        catScroll.setHorizontalScrollBarEnabled(false);
        final LinearLayout catRow = new LinearLayout(a);
        catRow.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < CAT_NAMES.length; i++) {
            final int ci = i;
            final TextView chip = chipView(CAT_NAMES[ci], settingsCategory == ci, accent, () -> {
                if (settingsCategory != ci) settingsScrollY = 0;
                settingsCategory = ci;
                host.onRefresh();
            });
            final LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-2, dp(34));
            clp.setMargins(0, 0, dp(6), 0);
            catRow.addView(chip, clp);
        }
        catScroll.addView(catRow);
        if (catScrollX > 0) {
            final int targetX = catScrollX;
            catScroll.getViewTreeObserver().addOnPreDrawListener(new android.view.ViewTreeObserver.OnPreDrawListener() {
                @Override public boolean onPreDraw() {
                    catScroll.getViewTreeObserver().removeOnPreDrawListener(this);
                    catScroll.scrollTo(targetX, 0);
                    catScroll.getViewTreeObserver().addOnScrollChangedListener(() -> catScrollX = catScroll.getScrollX());
                    return true;
                }
            });
        } else {
            catScroll.getViewTreeObserver().addOnScrollChangedListener(() -> catScrollX = catScroll.getScrollX());
        }
        wrap.addView(catScroll, new LinearLayout.LayoutParams(-1, -2));

        // Rounded settings card
        final LinearLayout card = new LinearLayout(a);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(pillDrawable(CARD, BORDER, 12));
        card.setPadding(dp(14), dp(12), dp(14), dp(10));
        final LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(-1, 0, 1);
        cardLp.setMargins(0, dp(10), 0, 0);

        final ScrollView sv = new ScrollView(a);
        final LinearLayout rows = new LinearLayout(a);
        rows.setOrientation(LinearLayout.VERTICAL);

        final SharedPreferences sp = ScopedPrefs.prefsForScope(a, registry, settingsScope);
        final SharedPreferences gamePrefs = a.getSharedPreferences(cfg.prefsName, Context.MODE_PRIVATE);

        if (registry.isSuite() && settingsCategory <= CAT_GAME) {
            final int count = registry.games().size() + 1;
            stepperRow(rows, "Settings for", scopeName, accent, () -> {
                settingsScope = (settingsScope + count - 1) % count;
                host.onRefresh();
            }, () -> {
                settingsScope = (settingsScope + 1) % count;
                host.onRefresh();
            });
        }

        if (settingsCategory == CAT_DISPLAY) { // Display
            final String[] scr = {"Touch", "Top", "Both", "Single", "Auto"};
            final int sIdx = Math.max(0, Math.min(4, sp.getInt("screen", 0)));
            stepperRow(rows, "Screen layout", scr[sIdx], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "screen", (sIdx + 4) % 5);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "screen", (sIdx + 1) % 5);
                host.onRefresh();
            });
            toggleRow(rows, "Connected dual-screen merge",
                    sp.getBoolean("single_one_camera", true) || sp.getBoolean("one_camera", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "single_one_camera", v);
                ScopedPrefs.putBoolean(a, registry, settingsScope, "one_camera", v);
                host.onRefresh();
            });
            toggleRow(rows, "Portrait (stacked screens)", sp.getBoolean("portrait", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "portrait", v);
                host.onRefresh();
            });
            toggleRow(rows, "FPS counter", sp.getBoolean("fps", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "fps", v);
                host.onRefresh();
            });
        } else if (settingsCategory == CAT_GRAPHICS) { // Graphics
            final boolean gpu = sp.getBoolean("gpu", cfg.gpuDefault);
            // Software or OpenGL (Compute is for developers only: --renderer compute).
            final String[] rens = {"Software", "OpenGL"};
            final Runnable flip = () -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "gpu", !gpu);
                ScopedPrefs.putBoolean(a, registry, settingsScope, "compute", false);
                host.onRefresh();
            };
            stepperRow(rows, "Renderer", rens[gpu ? 1 : 0], accent, flip, flip);
            final int sc = sp.getInt("scale", 2) >= 4 ? 4 : 2;
            stepperRow(rows, "Resolution", gpu ? (sc + "\u00d7") : "1\u00d7 (SW)", accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "scale", sc == 4 ? 2 : 4);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "scale", sc == 4 ? 2 : 4);
                host.onRefresh();
            });
            final int tex = ScopedPrefs.getTexFilter(sp);
            final String[] texs = ScopedPrefs.TEX_FILTER_NAMES;
            // (the OpenGL renderer only, the default: with Software the row shows Off and no xBR / HQ choices; the
            // setting is kept for when OpenGL is chosen again)
            final boolean texOn = gpu;
            stepperRow(rows, "Texture filter", texOn ? texs[tex] : "Off (OpenGL only)", accent, () -> {
                if (!texOn) return;
                ScopedPrefs.putInt(a, registry, settingsScope, "tex_filter", (tex + texs.length - 1) % texs.length);
                ScopedPrefs.remove(a, registry, settingsScope, "textures");
                host.onRefresh();
            }, () -> {
                if (!texOn) return;
                ScopedPrefs.putInt(a, registry, settingsScope, "tex_filter", (tex + 1) % texs.length);
                ScopedPrefs.remove(a, registry, settingsScope, "textures");
                host.onRefresh();
            });
            toggleRow(rows, "Smooth picture filter", sp.getBoolean("smooth", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "smooth", v);
                host.onRefresh();
            });
            final int sf = ScopedPrefs.getScreenFilter(sp);
            final String[] sfNames = ScopedPrefs.SCREEN_FILTER_NAMES;
            stepperRow(rows, "Screen filter", sfNames[sf], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "screen_filter",
                        (sf + sfNames.length - 1) % sfNames.length);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "screen_filter", (sf + 1) % sfNames.length);
                host.onRefresh();
            });
            final int fsi = ScopedPrefs.filterStrengthIndex(sp);
            stepperRow(rows, "Filter strength", (fsi * 10) + "%", accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "filter_strength", ((fsi + 10) % 11) * 10);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "filter_strength", ((fsi + 1) % 11) * 10);
                host.onRefresh();
            });
            final int fixes = Math.max(0, Math.min(3, sp.getInt("fixes", 0)));
            final String[] fixNames = {"Off", "Seams", "Warp", "Both"};
            stepperRow(rows, "3D fixes", fixNames[fixes], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "fixes", (fixes + 3) % 4);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "fixes", (fixes + 1) % 4);
                host.onRefresh();
            });
            final int[] wideModes = {0, 3, 1, 2};
            final String[] wideNames = {"4:3", "16:10", "16:9", "21:9"};
            final int curWm = sp.getBoolean("wide", false) ? Math.max(1, Math.min(3, sp.getInt("wide_mode", 1))) : 0;
            int wi = 0;
            for (int k = 0; k < wideModes.length; k++) if (wideModes[k] == curWm) wi = k;
            final int wideIdx = wi;
            stepperRow(rows, "Widescreen", wideNames[wideIdx], accent, () -> {
                final int nw = wideModes[(wideIdx + 3) % 4];
                ScopedPrefs.putBoolean(a, registry, settingsScope, "wide", nw != 0);
                if (nw != 0) ScopedPrefs.putInt(a, registry, settingsScope, "wide_mode", nw);
                host.onRefresh();
            }, () -> {
                final int nw = wideModes[(wideIdx + 1) % 4];
                ScopedPrefs.putBoolean(a, registry, settingsScope, "wide", nw != 0);
                if (nw != 0) ScopedPrefs.putInt(a, registry, settingsScope, "wide_mode", nw);
                host.onRefresh();
            });
            final int fr = ScopedPrefs.getFrameRate(sp);
            final String[] frs = ScopedPrefs.FRAME_RATE_NAMES;
            stepperRow(rows, "3D frame rate", frs[fr], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "frame_rate", (fr + frs.length - 1) % frs.length);
                ScopedPrefs.remove(a, registry, settingsScope, "interpolate");
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "frame_rate", (fr + 1) % frs.length);
                ScopedPrefs.remove(a, registry, settingsScope, "interpolate");
                host.onRefresh();
            });
            toggleRow(rows, "Smooth camera cuts", sp.getBoolean("smooth_cuts", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "smooth_cuts", v);
                host.onRefresh();
            });
            final int dof = ScopedPrefs.getCinemaDof(sp);
            stepperRow(rows, "Depth of field", gpu ? ScopedPrefs.CINEMA_NAMES[dof] : "Off (OpenGL only)", accent, () -> {
                if (!gpu) return;
                ScopedPrefs.putInt(a, registry, settingsScope, "cinema_dof", (dof + 2) % 3);
                host.onRefresh();
            }, () -> {
                if (!gpu) return;
                ScopedPrefs.putInt(a, registry, settingsScope, "cinema_dof", (dof + 1) % 3);
                host.onRefresh();
            });
        } else if (settingsCategory == CAT_CONTROLS) { // Controls
            final int pm = Math.max(0, Math.min(2, sp.getInt("pad_mode", 0)));
            final String[] pms = {"Auto", "Controller", "Touch"};
            stepperRow(rows, "Input mode", pms[pm], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "pad_mode", (pm + 2) % 3);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "pad_mode", (pm + 1) % 3);
                host.onRefresh();
            });
            toggleRow(rows, "Button actions", sp.getBoolean("pad_play", true), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "pad_play", v);
                host.onRefresh();
            });
            toggleRow(rows, "Analog stick movement", sp.getBoolean("stick", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "stick", v);
                host.onRefresh();
            });
            final int ih = Math.max(0, Math.min(1, sp.getInt("item_hold", 0)));
            stepperRow(rows, "Item ready (L / R)", ih == 1 ? "Toggle" : "Hold", accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "item_hold", 1 - ih);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "item_hold", 1 - ih);
                host.onRefresh();
            });
            toggleRow(rows, "D-pad quick-cycle", sp.getBoolean("quick_cycle", true), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "quick_cycle", v);
                host.onRefresh();
            });
            toggleRow(rows, "Lock-on (PH)", sp.getBoolean("lock_on", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "lock_on", v);
                host.onRefresh();
            });
            final PadMap pmCur = PadMap.parse(sp.getString(PadMap.PREF, null));
            final String[] layoutNames = {"Nintendo layout", "Xbox layout", "Custom layout"};
            actionRow(rows, "Controller button mapping", layoutNames[pmCur.layout()], "Configure", accent, () -> {
                page = PAGE_CONTROLLER_MAP;
                selectedDsBtn = -1;
                host.onRefresh();
            });
        } else if (settingsCategory == CAT_ACCESSIBILITY) { // (the in-game tab's rows and order)
            final boolean showPh = !registry.isSuite() ? cfg.boatControls
                    : (settingsScope == 0 || registry.games().get(
                            Math.max(0, Math.min(registry.games().size() - 1, settingsScope - 1))).boatControls);
            if (showPh) {
                toggleRow(rows, "Auto Puzzle Solve (PH)", sp.getBoolean("auto_puzzles", MenuRows.AUTO_PUZZLES_DEFAULT), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "auto_puzzles", v);
                    host.onRefresh();
                });
                toggleRow(rows, "Fishing assist (PH)", sp.getBoolean("fishing_assist", false), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "fishing_assist", v);
                    host.onRefresh();
                });
                toggleRow(rows, "Auto hourglass (PH)", sp.getBoolean("auto_hourglass", false), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "auto_hourglass", v);
                    host.onRefresh();
                });
            }
            toggleRow(rows, "HD dialogue text", sp.getBoolean("hd_text", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "hd_text", v);
                host.onRefresh();
            });
            toggleRow(rows, "Subtitles on touch screen", sp.getBoolean("subtitles", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "subtitles", v);
                host.onRefresh();
            });
            toggleRow(rows, "Ship and train hints", sp.getBoolean("vehicle_hints", true), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "vehicle_hints", v);
                host.onRefresh();
            });
            toggleRow(rows, "Button names in text", sp.getBoolean("button_text", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "button_text", v);
                host.onRefresh();
            });
            toggleRow(rows, "Button icons", sp.getBoolean("button_icons", true), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "button_icons", v);
                host.onRefresh();
            });
            toggleRow(rows, "Action prompt", sp.getBoolean("action_prompt", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "action_prompt", v);
                host.onRefresh();
            });
            final int promptStyle = ScopedPrefs.getPromptStyle(sp), styles = ScopedPrefs.PROMPT_STYLE_NAMES.length;
            stepperRow(rows, "Prompt style", ScopedPrefs.PROMPT_STYLE_NAMES[promptStyle], accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "prompt_style", (promptStyle + styles - 1) % styles);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "prompt_style", (promptStyle + 1) % styles);
                host.onRefresh();
            });
            // Setup Wizard preset, re-run action, and non-duplicate onboarding options (uses main's Accessibility tab).
            final int curPreset = curOb.playstylePreset;
            final Runnable togglePreset = () -> {
                final OnboardingModel.Settings next = curOb.copy();
                if (curPreset == OnboardingModel.PRESET_CLASSIC) OnboardingModel.applyEnhancedPresetMobile(next);
                else OnboardingModel.applyClassicPreset(next);
                next.setupWizardCompleted = true;
                next.setupWizardVersion = OnboardingModel.CURRENT_WIZARD_VERSION;
                ScopedPrefs.saveOnboardingSettings(a, registry, settingsScope, next);
                host.onRefresh();
            };
            stepperRow(rows, "Playstyle preset", OnboardingModel.presetName(curPreset), accent, togglePreset, togglePreset);
            actionRow(rows, "First-Time Setup Wizard",
                    "Walk through Playstyle, Visuals, Controls, Accessibility, and RetroAchievements",
                    "Re-run", accent, () -> openWizard(true));
            for (OnboardingModel.FeatureDescriptor fd : OnboardingModel.featuresForSection(
                    OnboardingModel.SECTION_ACCESSIBILITY, OnboardingModel.SHOW_PENDING_OPTIONS)) {
                if ("auto_blow".equals(fd.settingsKey) || "item_hold".equals(fd.settingsKey)
                        || "subtitles".equals(fd.settingsKey) || "button_text".equals(fd.settingsKey)
                        || "lid_key".equals(fd.settingsKey)) {
                    continue;
                }
                if (fd.isPending()) {
                    pendingRow(rows, fd.label, fd.description);
                    continue;
                }
                final OnboardingModel.ItemView iv = OnboardingModel.buildItemView(fd, curOb);
                if (fd.kind == OnboardingModel.KIND_TOGGLE) {
                    toggleRow(rows, fd.label, iv.chosen != 0, accent, v -> {
                        final OnboardingModel.Settings next = curOb.copy();
                        if (OnboardingModel.applyChoiceIndex(fd, v ? 1 : 0, next)) {
                            ScopedPrefs.saveOnboardingSettings(a, registry, settingsScope, next);
                            host.onRefresh();
                        }
                    });
                } else {
                    final int n = iv.choices.length;
                    stepperRow(rows, fd.label, iv.choices[iv.chosen], accent, () -> {
                        final OnboardingModel.Settings next = curOb.copy();
                        if (OnboardingModel.applyChoiceIndex(fd, (iv.chosen + n - 1) % n, next)) {
                            ScopedPrefs.saveOnboardingSettings(a, registry, settingsScope, next);
                            host.onRefresh();
                        }
                    }, () -> {
                        final OnboardingModel.Settings next = curOb.copy();
                        if (OnboardingModel.applyChoiceIndex(fd, (iv.chosen + 1) % n, next)) {
                            ScopedPrefs.saveOnboardingSettings(a, registry, settingsScope, next);
                            host.onRefresh();
                        }
                    });
                }
            }
        } else if (settingsCategory == CAT_GAME) { // Game
            final boolean eur = isEuropeRom(filesDir(), cfg.romRelPath, cfg.europeGameCode);
            final String[] langValues = eur ? EUR_LANG_VALUES : USA_LANG_VALUES;
            final String[] langLabels = eur ? EUR_LANG_LABELS : USA_LANG_LABELS;
            final int li = langIndex(langValues, sp.getString("language", "auto"));
            stepperRow(rows, "Firmware language", langLabels[li], accent, () -> {
                ScopedPrefs.putString(a, registry, settingsScope, "language", langValues[(li + langValues.length - 1) % langValues.length]);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putString(a, registry, settingsScope, "language", langValues[(li + 1) % langValues.length]);
                host.onRefresh();
            });
            final int mvi = ScopedPrefs.masterVolumeIndex(sp);
            stepperRow(rows, "Master volume", (mvi * 10) + "%", accent, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "master_volume", ((mvi + 10) % 11) * 10);
                host.onRefresh();
            }, () -> {
                ScopedPrefs.putInt(a, registry, settingsScope, "master_volume", ((mvi + 1) % 11) * 10);
                host.onRefresh();
            });
            final boolean showPh = !registry.isSuite() ? cfg.boatControls
                    : (settingsScope == 0 || registry.games().get(
                            Math.max(0, Math.min(registry.games().size() - 1, settingsScope - 1))).boatControls);
            if (showPh) {
                toggleRow(rows, "Free sailing (PH)", sp.getBoolean("free_sailing", true), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "free_sailing", v);
                    host.onRefresh();
                });
                final String[] sailNames = {"Normal", "1.5x", "2x"};
                final int sailIdx = Math.max(0, Math.min(2, sp.getInt("sail_speed", 0)));
                stepperRow(rows, "Sailing speed (PH)", sailNames[sailIdx], accent, () -> {
                    ScopedPrefs.putInt(a, registry, settingsScope, "sail_speed", (sailIdx + 2) % 3);
                    host.onRefresh();
                }, () -> {
                    ScopedPrefs.putInt(a, registry, settingsScope, "sail_speed", (sailIdx + 1) % 3);
                    host.onRefresh();
                });
                final boolean seaInv = sp.getBoolean("sea_cam_invert", false);
                stepperRow(rows, "Sea camera (PH)", seaInv ? "Inverted" : "Normal", accent, () -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "sea_cam_invert", !seaInv);
                    host.onRefresh();
                }, () -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "sea_cam_invert", !seaInv);
                    host.onRefresh();
                });
                toggleRow(rows, "Gongoron on buttons (PH)", sp.getBoolean("goron_direct", false), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "goron_direct", v);
                    host.onRefresh();
                });
                toggleRow(rows, "Rumble (PH)", sp.getBoolean("rumble", false), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "rumble", v);
                    host.onRefresh();
                });
            }
            // (both games: the same rows, as on the PC's launcher)
            toggleRow(rows, "Adventure menu", sp.getBoolean("adventure_menu", true), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "adventure_menu", v);
                host.onRefresh();
            });
            toggleRow(rows, "Free camera", sp.getBoolean("free_cam", false), accent, v -> {
                ScopedPrefs.putBoolean(a, registry, settingsScope, "free_cam", v);
                host.onRefresh();
            });
            // Spirit Tracks: Phantom Zelda (st_zelda.hpp; the PC launcher's "Phantom Zelda"), the USA release's.
            final boolean showSt = !registry.isSuite() ? cfg.trainControls
                    : (settingsScope == 0 || registry.games().get(
                            Math.max(0, Math.min(registry.games().size() - 1, settingsScope - 1))).trainControls);
            if (showSt) {
                final String[] zeldaNames = {"Drawn path (DS)", "Free move", "Direct"};
                final int zi = Math.max(0, Math.min(2, sp.getInt("zelda_move", 0)));
                stepperRow(rows, "Phantom Zelda (ST)", zeldaNames[zi], accent, () -> {
                    ScopedPrefs.putInt(a, registry, settingsScope, "zelda_move", (zi + 2) % 3);
                    host.onRefresh();
                }, () -> {
                    ScopedPrefs.putInt(a, registry, settingsScope, "zelda_move", (zi + 1) % 3);
                    host.onRefresh();
                });
                toggleRow(rows, "Spirit Flute Auto Blow (ST)", sp.getBoolean("auto_blow", true), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "auto_blow", v);
                    host.onRefresh();
                });
                toggleRow(rows, "Spirit Flute Auto Duet (ST)", sp.getBoolean("auto_duet", false), accent, v -> {
                    ScopedPrefs.putBoolean(a, registry, settingsScope, "auto_duet", v);
                    host.onRefresh();
                });
            }
            for (OnboardingModel.FeatureDescriptor fd : OnboardingModel.featuresForSection(
                    OnboardingModel.SECTION_AUDIO_QOL, OnboardingModel.SHOW_PENDING_OPTIONS)) {
                if (fd.isPending()) pendingRow(rows, fd.label, fd.description);
            }
            if (cfg.achievementsHandler != null) {
                final File achFile = new File(filesDir(), "saves/achievements.txt");
                actionRow(rows, "Achievements", cfg.achievementsHandler.menuLabel(achFile, false), "View", accent,
                        host::onAchievements);
            }
        } else if (settingsCategory == CAT_LAUNCHER) { // Launcher: this game's music and picture, then both games
            final SharedPreferences ux = uxPrefs();
            if (registry.isSuite() && registry.games().size() == 2) {
                final int layout = LauncherUx.clampLayout(ux.getInt(LauncherUx.KEY_LAYOUT, 0));
                final Runnable flipLayout = () -> { ux.edit().putInt(LauncherUx.KEY_LAYOUT, 1 - layout).apply(); host.onRefresh(); };
                stepperRow(rows, "Home layout", layout == 1 ? "Side by side" : "Original", accent, flipLayout, flipLayout);
            }
            if ("ph".equals(cfg.gameId)) {
                actionRow(rows, "Trophy icons (.zip)", "Your own trophy-icons folder, zipped. Nothing is downloaded or shipped.", "Import", accent, host::onImportTrophyIcons);
            }
            if (music != null && LauncherMusic.available() && music.trackCount(cfg.gameId) > 0) {
                final int count = music.trackCount(cfg.gameId);
                final int index = music.trackIndex(cfg.gameId, ux.getString(LauncherUx.musicKey(cfg.gameId), ""));
                stepperRow(rows, "Music (" + cfg.shortTitle + ")", LauncherUx.musicLabel(index, count), accent, () -> {
                    ux.edit().putString(LauncherUx.musicKey(cfg.gameId),
                            music.choiceForIndex(cfg.gameId, LauncherUx.stepMusicIndex(index, count, -1))).apply();
                    host.onRefresh();
                }, () -> {
                    ux.edit().putString(LauncherUx.musicKey(cfg.gameId),
                            music.choiceForIndex(cfg.gameId, LauncherUx.stepMusicIndex(index, count, 1))).apply();
                    host.onRefresh();
                });
                final String musicHelp = index < 0 ? "Off for this game. The other game keeps its own choice."
                        : !hs.hasRom ? "No ROM to take it from yet. Silence until this game has one."
                        : music.status() == LauncherMusic.Status.Making
                                ? "Making it from your ROM. This takes a few seconds, once per track."
                        : music.status() == LauncherMusic.Status.Failed
                                ? "This one could not be made from your ROM, so the launcher is silent."
                        : "Made on this phone from your own ROM and kept in the app's private folder. It stops before a game starts.";
                final TextView mh = text(musicHelp, 11, MUTED, false);
                mh.setPadding(0, 0, 0, dp(6));
                rows.addView(mh);
                final int volume = LauncherUx.clampVolume(ux.getInt(LauncherUx.KEY_VOLUME, LauncherUx.DEFAULT_VOLUME));
                stepperRow(rows, "Volume", (volume * 10) + "%", accent, () -> {
                    ux.edit().putInt(LauncherUx.KEY_VOLUME, Math.max(0, volume - 1)).apply();
                    host.onRefresh();
                }, () -> {
                    ux.edit().putInt(LauncherUx.KEY_VOLUME, Math.min(10, volume + 1)).apply();
                    host.onRefresh();
                });
                final int launchSound = LauncherUx.launchRowChoice(
                        ux.getInt(LauncherUx.KEY_LAUNCHER_SOUNDS, 0),
                        ux.getInt(LauncherUx.KEY_LAUNCH_SOUND, LauncherUx.LAUNCH_PUZZLE));
                final String[] launchNames = {"Puzzle solved", "Item get", "Small item",
                        "Heart container", "Gem", "Off"};
                final java.util.function.IntConsumer writeLaunchSound = choice -> {
                    ux.edit().putInt(LauncherUx.KEY_LAUNCHER_SOUNDS,
                                    choice == LauncherUx.LAUNCH_OFF ? 0 : 1)
                            .putInt(LauncherUx.KEY_LAUNCH_SOUND, choice).apply();
                    host.onRefresh();
                };
                stepperRow(rows, "Launch sound", launchNames[launchSound], accent,
                        () -> writeLaunchSound.accept((launchSound + 5) % 6),
                        () -> writeLaunchSound.accept((launchSound + 1) % 6));
                final TextView sh2 = text("On Play, Start and Resume only, from that game's own ROM, "
                        + "in memory only. The game starts when it ends.", 11, MUTED, false);
                sh2.setPadding(0, 0, 0, dp(6));
                rows.addView(sh2);
            }
            final String pictureKey = LauncherUx.continuePictureKey(cfg.gameId);
            final boolean picture = ux.contains(pictureKey) ? ux.getBoolean(pictureKey, false)
                    : ux.getBoolean(LauncherUx.KEY_CONTINUE_PICTURE, false);
            toggleRow(rows, "Continue picture (" + cfg.shortTitle + ")", picture, accent, v -> {
                ux.edit().putBoolean(pictureKey, v).apply();
                artByGame.remove(cfg.gameId);
                host.onRefresh();
            });
            final TextView cpHelp = text("For this game: where you left off, whole, or its scene. Anyone who opens this can see it. A custom background takes precedence.", 11, MUTED, false);
            cpHelp.setPadding(0, 0, 0, dp(6));
            rows.addView(cpHelp);
            toggleRow(rows, "Reduced intro motion", ux.getBoolean(LauncherUx.KEY_SPLASH_FADE, false), accent, v -> {
                ux.edit().putBoolean(LauncherUx.KEY_SPLASH_FADE, v).apply();
                host.onRefresh();
            });
            final TextView introHelp = text("Plays every time the launcher opens. Any button skips it.", 11, MUTED, false);
            introHelp.setPadding(0, 0, 0, dp(6));
            rows.addView(introHelp);
            actionRow(rows, "Replay intro", "The hourglass turn again. The music does not restart.", "Replay", accent,
                    () -> maybeShowSplash(false, false, true, false));
            actionRow(rows, "Launcher background", hasCustomBackground() ? "Custom image active" : "Original scene art",
                    "Choose", accent, this::pickBackground);
            if (hasCustomBackground()) {
                actionRow(rows, "Reset background", "Restore the original scene", "Reset", accent, () -> {
                    clearBackground();
                    artByGame.remove(cfg.gameId);
                    host.onRefresh();
                });
            }
            if (UpdateCheck.supported(cfg)) {
                toggleRow(rows, "Check GitHub for updates", UpdateCheck.enabled(cfg, gamePrefs), accent, v -> {
                    for (GameConfig g : registry.games()) {  // one app, one answer, both games
                        a.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).edit()
                                .putBoolean(UpdateCheck.PREF_ON, v).apply();
                    }
                    host.onRefresh();
                });
            }
        } else if (settingsCategory == CAT_FILES) { // Files, for the game chosen on the home screen
            final TextView filesFor = text("Files for " + cfg.shortTitle, 12, MUTED, true);
            filesFor.setPadding(0, 0, 0, dp(4));
            rows.addView(filesFor);
            actionRow(rows, cfg.shortTitle + " ROM", hs.romSummary == null ? "Not installed"
                    : hs.romNote != null && !hs.romNote.isEmpty() ? hs.romSummary + ". " + hs.romNote : hs.romSummary, "Choose", accent,
                    hs.hasRom ? host::onGameRom : host::onPickRom);
            actionRow(rows, "Save file (.sav)", "Import or export battery save", "Manage", accent, host::onSaveFile);
            if (cfg.shell && hs.hasRom && hs.hasModule) {
                actionRow(rows, "Compiled game binary",
                        hs.moduleStale ? "Needs update" : "Built", "Rebuild", accent,
                        host::onBuildGame);
            }
            if (registry.isSuite() && hs.hasRom) {
                actionRow(rows, "Uninstall " + cfg.shortTitle, "Keeps saves and save states", "Uninstall", accent,
                        host::onUninstall);
            }
            if (hs.showMoveFromStandalone) {
                actionRow(rows, "Import standalone data", "Copy saves & settings from standalone app", "Import", accent,
                        host::onMoveFromStandalone);
            }
            if (hs.showMoveToSuite) {
                actionRow(rows, "Export to Phantom Tracks", "Move saves to the unified app", "Export", accent,
                        host::onExportSuiteBundle);
            }
        } else if (settingsCategory == CAT_ADVANCED) { // Advanced (Dev tools + Test States + Logs)
            toggleRow(rows, "Dev menu (in-game)", gamePrefs.getBoolean("dev", false), accent, v -> {
                gamePrefs.edit().putBoolean("dev", v).apply();
                host.onRefresh();
            });
            toggleRow(rows, "Performance log", gamePrefs.getBoolean("perf_log", false), accent, v -> {
                gamePrefs.edit().putBoolean("perf_log", v).apply();
                host.onRefresh();
            });
            actionRow(rows, "View / share log.txt", "Inspect runtime diagnostics", "Open", accent, host::onViewLog);
            if (gamePrefs.getBoolean("dev", false)) {  // (as on PC: only with the Dev menu on)
                actionRow(rows, "Dev saves (.zip)", "A save pack for the Dev menu's Story saves (both games)", "Import",
                        accent, host::onImportSavePack);
            }
            actionRow(rows, "Import test state (.state)", "Add state to teststates/ for quick launch", "Import", accent,
                    host::onImportTestState);
            for (File st : hs.testStates) {
                actionRow(rows, st.getName(), "Launch directly with --dev --load-state", "Launch", accent,
                        () -> host.onLaunchTestState(st));
            }
        }

        sv.addView(rows);
        if (settingsScrollY > 0) {
            final int targetY = settingsScrollY;
            sv.getViewTreeObserver().addOnPreDrawListener(new android.view.ViewTreeObserver.OnPreDrawListener() {
                @Override public boolean onPreDraw() {
                    sv.getViewTreeObserver().removeOnPreDrawListener(this);
                    sv.scrollTo(0, targetY);
                    sv.getViewTreeObserver().addOnScrollChangedListener(() -> settingsScrollY = sv.getScrollY());
                    return true;
                }
            });
        } else {
            sv.getViewTreeObserver().addOnScrollChangedListener(() -> settingsScrollY = sv.getScrollY());
        }
        card.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1));

        // Card footer with Restore defaults (not on Files: nothing there is a default)
        if (settingsCategory != CAT_FILES) {
        final LinearLayout foot = new LinearLayout(a);
        foot.setOrientation(LinearLayout.HORIZONTAL);
        foot.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        foot.setPadding(0, dp(8), 0, 0);
        final TextView restore = chipView("Restore defaults", false, accent, () -> {
            ScopedPrefs.restoreCategoryDefaults(a, registry, settingsScope, settingsCategory, cfg.gpuDefault);
            host.onRefresh();
        });
        foot.addView(restore, new LinearLayout.LayoutParams(dp(150), dp(34)));
        card.addView(foot);
        }

        wrap.addView(card, cardLp);
        return wrap;
    }

    // ---- Visual Controller Mapping View -----------------------------------------------------------------------------

    private View buildControllerMap(int accent, Host host, boolean landscape) {
        final SharedPreferences sp = ScopedPrefs.prefsForScope(a, registry, settingsScope);
        final PadMap pm = PadMap.parse(sp.getString(PadMap.PREF, null));
        final int layout = pm.layout();

        final LinearLayout wrap = new LinearLayout(a);
        wrap.setOrientation(LinearLayout.VERTICAL);
        wrap.setPadding(dp(18), dp(14), dp(18), dp(12));

        // Header row: Back button + Title + Presets
        final LinearLayout header = new LinearLayout(a);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);

        final TextView backBtn = chipView("\u2190 Back", false, accent, () -> {
            selectedDsBtn = -1;
            page = PAGE_SETTINGS;
            settingsCategory = CAT_CONTROLS;
            host.onRefresh();
        });
        final LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(dp(84), dp(34));
        blp.setMargins(0, 0, dp(12), 0);
        header.addView(backBtn, blp);

        final LinearLayout titleCol = new LinearLayout(a);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        titleCol.addView(text("Controller Mapping", 19, TEXT, true));
        final String hintText = selectedDsBtn >= 0
                ? "Selected " + (selectedDsBtn < PadMap.SWAP ? "DS " : "") + "\"" + PadMap.SLOT_NAMES[selectedDsBtn] + "\" — press a gamepad button or tap a target"
                : "On foot, every game • Tap a button to swap • Train, ship and salvage arm: in the game, Controls, Gamepad buttons";
        titleCol.addView(text(hintText, 11.5f, selectedDsBtn >= 0 ? accent : MUTED, selectedDsBtn >= 0));
        header.addView(titleCol, new LinearLayout.LayoutParams(0, -2, 1));

        // Preset chips (Nintendo / Xbox)
        final TextView nintendoChip = chipView("Nintendo", layout == 0, accent, () -> {
            ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, PadMap.preset(PadMap.NINTENDO));
            selectedDsBtn = -1;
            host.onRefresh();
        });
        final LinearLayout.LayoutParams nlp = new LinearLayout.LayoutParams(dp(92), dp(34));
        nlp.setMargins(dp(6), 0, dp(6), 0);
        header.addView(nintendoChip, nlp);

        final TextView xboxChip = chipView("Xbox", layout == 1, accent, () -> {
            ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, PadMap.preset(PadMap.XBOX));
            selectedDsBtn = -1;
            host.onRefresh();
        });
        header.addView(xboxChip, new LinearLayout.LayoutParams(dp(74), dp(34)));
        wrap.addView(header, new LinearLayout.LayoutParams(-1, -2));

        // Main card containing visual controller + bindings list
        final LinearLayout body = new LinearLayout(a);
        body.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        final LinearLayout.LayoutParams bodyLp = new LinearLayout.LayoutParams(-1, 0, 1);
        bodyLp.setMargins(0, dp(10), 0, 0);

        // Visual controller card
        final LinearLayout diagramCard = new LinearLayout(a);
        diagramCard.setOrientation(LinearLayout.VERTICAL);
        diagramCard.setBackground(pillDrawable(CARD, BORDER, 12));
        diagramCard.setPadding(dp(8), dp(8), dp(8), dp(8));

        final ControllerDiagramView diagram = new ControllerDiagramView(a);
        diagram.bind(pm, accent, selectedDsBtn, padId -> {
            if (selectedDsBtn >= 0) {
                pm.bind(selectedDsBtn, padId);
                ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, pm.toString());
                selectedDsBtn = -1;
            } else {
                for (int i = 0; i < pm.pad.length; i++) {
                    if (padId.equals(pm.pad[i])) {
                        selectedDsBtn = i;
                        break;
                    }
                }
            }
            host.onRefresh();
        });
        diagramCard.addView(diagram, new LinearLayout.LayoutParams(-1, -1));

        // Bindings list card
        final LinearLayout listCard = new LinearLayout(a);
        listCard.setOrientation(LinearLayout.VERTICAL);
        listCard.setBackground(pillDrawable(CARD, BORDER, 12));
        listCard.setPadding(dp(12), dp(10), dp(12), dp(10));

        final ScrollView listScroll = new ScrollView(a);
        final LinearLayout listRows = new LinearLayout(a);
        listRows.setOrientation(LinearLayout.VERTICAL);

        for (int i = 0; i < PadMap.SLOT_NAMES.length; i++) {
            final int idx = i;
            final boolean sel = (selectedDsBtn == i);
            final LinearLayout row = new LinearLayout(a);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(10), dp(8), dp(10), dp(8));
            row.setBackground(pillDrawable(sel ? blendAlpha(accent, CARD, 0x33) : BG, sel ? accent : BORDER, 8));
            row.setFocusable(true);
            row.setClickable(true);
            row.setOnClickListener(v -> {
                selectedDsBtn = (selectedDsBtn == idx) ? -1 : idx;
                host.onRefresh();
            });

            final TextView dsBadge = text(i < PadMap.SWAP ? PadMap.DS_NAMES[i] : i == PadMap.SWAP ? "Swap" : "Blow", 12, sel ? INK : TEXT, true);
            dsBadge.setGravity(Gravity.CENTER);
            dsBadge.setBackground(pillDrawable(sel ? accent : CARD_HOVER, sel ? accent : BORDER, 6));
            dsBadge.setPadding(dp(6), dp(4), dp(6), dp(4));
            final LinearLayout.LayoutParams dblp = new LinearLayout.LayoutParams(dp(58), -2);
            dblp.setMargins(0, 0, dp(10), 0);
            row.addView(dsBadge, dblp);

            final TextView physTv = text(PadMap.label(pm.pad[i]), 12.5f, sel ? TEXT : MUTED, sel);
            row.addView(physTv, new LinearLayout.LayoutParams(0, -2, 1));

            final TextView stateTv = text(sel ? "Listening\u2026" : "Swap", 11, sel ? accent : DIM, sel);
            row.addView(stateTv);

            final LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-1, -2);
            rlp.setMargins(0, 0, 0, dp(6));
            listRows.addView(row, rlp);
        }
        listScroll.addView(listRows);
        listCard.addView(listScroll, new LinearLayout.LayoutParams(-1, -1));

        if (landscape) {
            final LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(0, -1, 1.35f);
            dlp.setMargins(0, 0, dp(10), 0);
            body.addView(diagramCard, dlp);
            body.addView(listCard, new LinearLayout.LayoutParams(0, -1, 1f));
        } else {
            final LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(-1, dp(230));
            dlp.setMargins(0, 0, 0, dp(10));
            body.addView(diagramCard, dlp);
            body.addView(listCard, new LinearLayout.LayoutParams(-1, 0, 1));
        }

        wrap.addView(body, bodyLp);
        return wrap;
    }

    private String gamesSummary() {
        final List<GameConfig> games = registry.games();
        if (games.isEmpty()) return "supported DS titles";
        if (games.size() == 1) return games.get(0).shortTitle;
        final StringBuilder sb = new StringBuilder();
        for (int i = 0; i < games.size(); i++) {
            if (i > 0) sb.append(i == games.size() - 1 ? " and " : ", ");
            sb.append(games.get(i).shortTitle);
        }
        return sb.toString();
    }

    // ---- About View -------------------------------------------------------------------------------------------------

    private View buildAbout(int accent, Host host, boolean landscape) {
        final ScrollView sv = new ScrollView(a);
        final LinearLayout wrap = new LinearLayout(a);
        wrap.setOrientation(LinearLayout.VERTICAL);
        wrap.setPadding(dp(20), dp(16), dp(20), dp(20));

        wrap.addView(text("About", 20, TEXT, true));
        final TextView sub = text("Phantom Tracks unified DS static recompilation suite.", 12, MUTED, false);
        sub.setPadding(0, dp(2), 0, dp(12));
        wrap.addView(sub);

        final LinearLayout grid = new LinearLayout(a);
        grid.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);

        final LinearLayout left = new LinearLayout(a);
        left.setOrientation(LinearLayout.VERTICAL);
        left.setBackground(pillDrawable(CARD, BORDER, 12));
        left.setPadding(dp(16), dp(16), dp(16), dp(16));
        left.addView(text("Phantom Tracks", 18, TEXT, true));
        final TextView ver = text("Build " + cfg.versionLabel(), 12, accent, true);
        ver.setPadding(0, dp(2), 0, dp(10));
        left.addView(ver);
        left.addView(text("Native Android & PC port suite for " + gamesSummary() + ".\n\n"
                + "Includes no original Nintendo game data. Plays exclusively from your own dumped .nds ROMs.",
                12, MUTED, false));
        final TextView gh = chipView("Open GitHub Repository", false, accent, host::onOpenGitHub);
        final LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(-1, dp(38));
        blp.setMargins(0, dp(12), 0, 0);
        left.addView(gh, blp);
        final TextView rb = chipView("Report a Bug / Issue", false, accent, host::onReportBug);
        final LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-1, dp(38));
        rlp.setMargins(0, dp(8), 0, 0);
        left.addView(rb, rlp);

        final LinearLayout right = new LinearLayout(a);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setBackground(pillDrawable(CARD, BORDER, 12));
        right.setPadding(dp(16), dp(16), dp(16), dp(16));
        right.addView(text("Credits & Open Source", 15, TEXT, true));
        final String[][] credits = {
                {"melonDS (GPLv3)", "ARM7, GPU, and audio core emulation"},
                {"SDL3", "Cross-platform windowing, rendering, and input"},
                {"TinyCC", "Embedded runtime C compiler for ROM modules"},
                {"Inter Font", "UI typography"},
                {"RocknRoll One Font", "HD dialogue typography"},
                {"stb_truetype", "Single-header TrueType font rasterizer"},
        };
        for (String[] c : credits) {
            final LinearLayout cr = new LinearLayout(a);
            cr.setOrientation(LinearLayout.VERTICAL);
            cr.setBackground(pillDrawable(BG, BORDER, 8));
            cr.setPadding(dp(10), dp(8), dp(10), dp(8));
            final LinearLayout.LayoutParams crlp = new LinearLayout.LayoutParams(-1, -2);
            crlp.setMargins(0, dp(8), 0, 0);
            cr.addView(text(c[0], 13, TEXT, true));
            cr.addView(text(c[1], 11, MUTED, false));
            right.addView(cr, crlp);
        }

        if (landscape) {
            final LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(0, -2, 1);
            llp.setMargins(0, 0, dp(12), 0);
            grid.addView(left, llp);
            grid.addView(right, new LinearLayout.LayoutParams(0, -2, 1));
        } else {
            final LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(-1, -2);
            llp.setMargins(0, 0, 0, dp(12));
            grid.addView(left, llp);
            grid.addView(right, new LinearLayout.LayoutParams(-1, -2));
        }
        wrap.addView(grid);

        // Contributor credits below the grid, inside the same scroll view.
        // The version, GitHub and bug rows above stay separate from the credits,
        // so updating credits never touches settings or version logic. The
        // repository LICENSE and NOTICE files are the detailed source of truth.
        aboutCard(wrap, "Project and contributors", new String[][]{
                {"dguillot-gh", "Creator and maintainer, the shared engine, both games, and most of everything else."},
                {"Eladerino", "Performance work, controller and touch controls, menus, the launcher features, and the Switch port."},
                {"chouette-cc", "Language selection, European release support, HD dialogue text, and achievements."},
                {"Krutonium", "Linux and Nix builds, and button-controls ROM support."},
                {"CyrosX", "macOS support and the unified build workflows."},
                {"Juevan", "Brazilian Portuguese release support, subtitles, and HD text fixes."},
                {"Vizpok", "A lot of PC improvement work, still being ported over."},
        }, null);
        aboutCard(wrap, "Built on earlier work", new String[][]{
                {"JonathanDC64", "FFCCEOT-Recomp, whose game-agnostic recompiler and DS runtime this engine grew from."},
                {"LinkFarore", "PH-PC-Recomp and ST-PC-Recomp, an inspiration for this project and the origin of a long list of features and methods, credited part by part in the NOTICE files."},
                {"zeldaret", "The zeldaret/ph and zeldaret/st decompilation projects, for names and other facts."},
                {"melonDS", "For the parts of the DS that are not recompiled."},
        }, null);
        aboutCard(wrap, "Open source parts", new String[][]{
                {"Libraries and tools", "TinyCC, LLVM clang and lld, SDL, stb, font8x8, hqx, Hyllian's xBR work, the Inter and RocknRoll One fonts, and Kenney's Input Prompts."},
                {"Android and Windows compiler builds", "Work from Termux and llvm-mingw, with libxml2, zlib, Zstandard, libffi and GNU libiconv."},
        }, "This is an unofficial fan project. It is not made by, affiliated with or endorsed by Nintendo. "
                + "No game code, art, music or other game data comes with this program. Each game is built on "
                + "your own device from your own copy, and anything you build from your copy should stay yours.\n\n"
                + "Phantom Tracks is free software under GPL-3.0. The LICENSE and NOTICE files in the repository "
                + "list every part, where it came from, and its licence.\n\n"
                + "Thank you to everyone who tested builds, reported bugs, and told us plainly when something felt wrong.");
        sv.addView(wrap);
        return sv;
    }

    /** One full-width About credits card: a title, name and description rows, and an optional note. */
    private void aboutCard(LinearLayout parent, String title, String[][] rows, String note) {
        final LinearLayout card = new LinearLayout(a);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(pillDrawable(CARD, BORDER, 12));
        card.setPadding(dp(16), dp(16), dp(16), dp(16));
        card.addView(text(title, 15, TEXT, true));
        for (String[] row : rows) {
            final LinearLayout r = new LinearLayout(a);
            r.setOrientation(LinearLayout.VERTICAL);
            r.setBackground(pillDrawable(BG, BORDER, 8));
            r.setPadding(dp(10), dp(8), dp(10), dp(8));
            final LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-1, -2);
            rlp.setMargins(0, dp(8), 0, 0);
            r.addView(text(row[0], 13, TEXT, true));
            r.addView(text(row[1], 11, MUTED, false));
            card.addView(r, rlp);
        }
        if (note != null) {
            final TextView n = text(note, 11, MUTED, false);
            n.setPadding(0, dp(10), 0, 0);
            card.addView(n);
        }
        final LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-1, -2);
        clp.setMargins(0, dp(12), 0, 0);
        parent.addView(card, clp);
    }

    // ---- Settings Row Helpers ---------------------------------------------------------------------------------------

    private String scopeLabel() {
        if (!registry.isSuite() || settingsScope == 0) {
            return registry.isSuite() ? "All games (shared)" : cfg.shortTitle;
        }
        return registry.games().get(Math.max(0, Math.min(registry.games().size() - 1, settingsScope - 1))).shortTitle;
    }

    private void stepperRow(LinearLayout parent, String label, String value, int accent,
                            Runnable onPrev, Runnable onNext) {
        final LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(7), 0, dp(7));
        row.addView(text(label, 13, TEXT, false), new LinearLayout.LayoutParams(0, -2, 1));

        final TextView prev = chipView("<", false, accent, onPrev);
        row.addView(prev, new LinearLayout.LayoutParams(dp(34), dp(32)));
        final TextView val = text(value, 13, TEXT, true);
        val.setGravity(Gravity.CENTER);
        row.addView(val, new LinearLayout.LayoutParams(dp(116), -2));
        final TextView next = chipView(">", false, accent, onNext);
        row.addView(next, new LinearLayout.LayoutParams(dp(34), dp(32)));
        parent.addView(row);
    }

    private interface BoolCb { void onChanged(boolean v); }

    private void toggleRow(LinearLayout parent, String label, boolean on, int accent, BoolCb cb) {
        final LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(7), 0, dp(7));
        row.addView(text(label, 13, TEXT, false), new LinearLayout.LayoutParams(0, -2, 1));
        final TextView pill = chipView(on ? "On" : "Off", on, accent, () -> cb.onChanged(!on));
        row.addView(pill, new LinearLayout.LayoutParams(dp(64), dp(30)));
        parent.addView(row);
    }

    private void actionRow(LinearLayout parent, String label, String sub, String btnText, int accent, Runnable onClick) {
        final LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(7), 0, dp(7));

        final LinearLayout col = new LinearLayout(a);
        col.setOrientation(LinearLayout.VERTICAL);
        col.addView(text(label, 13, TEXT, false));
        if (sub != null && !sub.isEmpty()) col.addView(text(sub, 11, MUTED, false));
        row.addView(col, new LinearLayout.LayoutParams(0, -2, 1));

        final TextView btn = chipView(btnText, false, accent, onClick);
        row.addView(btn, new LinearLayout.LayoutParams(dp(96), dp(32)));
        parent.addView(row);
    }

    private void pendingRow(LinearLayout parent, String label, String sub) {
        final LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(7), 0, dp(7));

        final LinearLayout col = new LinearLayout(a);
        col.setOrientation(LinearLayout.VERTICAL);
        col.addView(text(label, 13, DIM, false));
        if (sub != null && !sub.isEmpty()) col.addView(text(sub, 11, DIM, false));
        row.addView(col, new LinearLayout.LayoutParams(0, -2, 1));

        final TextView badge = text("Coming Soon", 11, DIM, true);
        badge.setGravity(Gravity.CENTER);
        badge.setPadding(dp(10), dp(4), dp(10), dp(4));
        badge.setBackground(pillDrawable(BG, BORDER, 12));
        row.addView(badge, new LinearLayout.LayoutParams(-2, -2));
        parent.addView(row);
    }

    // ---- First-Time Setup Wizard View ("How Do You Want to Play?") --------------------------------------------------

    private View buildWizard(int accent, Host host, boolean landscape) {
        final LinearLayout wrap = new LinearLayout(a);
        wrap.setOrientation(LinearLayout.VERTICAL);
        wrap.setBackgroundColor(BG);
        wrap.setPadding(dp(landscape ? 24 : 14), dp(12), dp(landscape ? 24 : 14), dp(12));

        final int step = wizard.currentStep();
        final String[] stepLabels = {"1. Style", "2. Visuals", "3. Controls", "4. Audio", "5. Review"};
        final LinearLayout stepRow = new LinearLayout(a);
        stepRow.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < OnboardingModel.STEP_COUNT; i++) {
            final int si = i;
            final boolean active = (si == step);
            final boolean done = (si < step);
            final TextView pill = chipView(stepLabels[si], active, done ? GOOD : accent, () -> {
                wizard.goToStep(si);
                host.onRefresh();
            });
            final LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(0, dp(32), 1);
            if (i < OnboardingModel.STEP_COUNT - 1) plp.setMargins(0, 0, dp(4), 0);
            stepRow.addView(pill, plp);
        }
        wrap.addView(stepRow, new LinearLayout.LayoutParams(-1, -2));

        // Header + live RetroAchievements badge
        final LinearLayout hdr = new LinearLayout(a);
        hdr.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        hdr.setGravity(landscape ? Gravity.CENTER_VERTICAL : Gravity.START);
        hdr.setPadding(0, dp(10), 0, dp(8));

        final LinearLayout titleCol = new LinearLayout(a);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        titleCol.addView(text(OnboardingModel.stepTitle(step), landscape ? 20 : 18, TEXT, true));
        titleCol.addView(text(OnboardingModel.stepSubtitle(step), 12, MUTED, false));
        hdr.addView(titleCol, landscape ? new LinearLayout.LayoutParams(0, -2, 1)
                : new LinearLayout.LayoutParams(-1, -2));

        final OnboardingModel.RaStatus ra = OnboardingModel.evaluateRaStatus(wizard.draftSettings());
        final int raColor = ra.hardcoreEligible ? GOOD : WARN;
        final TextView raPill = text("  \u2022  " + ra.shortBadge() + "  ", 11, raColor, true);
        raPill.setPadding(dp(8), dp(4), dp(8), dp(4));
        raPill.setBackground(pillDrawable(CARD, raColor, 12));
        final LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-2, -2);
        if (!landscape) rlp.setMargins(0, dp(6), 0, 0);
        hdr.addView(raPill, rlp);
        wrap.addView(hdr, new LinearLayout.LayoutParams(-1, -2));

        // Scrollable step body
        final ScrollView sv = new ScrollView(a);
        final LinearLayout body = new LinearLayout(a);
        body.setOrientation(LinearLayout.VERTICAL);

        if (step == OnboardingModel.STEP_PLAYSTYLE) {
            final LinearLayout cardsWrap = new LinearLayout(a);
            cardsWrap.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
            final List<OnboardingModel.PlaystyleCard> cards = wizard.playstyleCards();
            for (int i = 0; i < cards.size(); i++) {
                final OnboardingModel.PlaystyleCard c = cards.get(i);
                final boolean sel = (wizard.selectedPreset() == c.preset);
                final LinearLayout card = new LinearLayout(a);
                card.setOrientation(LinearLayout.VERTICAL);
                card.setPadding(dp(14), dp(12), dp(14), dp(12));
                card.setBackground(pillDrawable(sel ? CARD_HOVER : CARD, sel ? accent : BORDER, 12));
                card.setFocusable(true);
                card.setClickable(true);
                card.setOnClickListener(v -> {
                    wizard.selectPreset(c.preset);
                    host.onRefresh();
                });

                final LinearLayout top = new LinearLayout(a);
                top.setOrientation(LinearLayout.HORIZONTAL);
                top.setGravity(Gravity.CENTER_VERTICAL);
                top.addView(text(c.title, 15, sel ? accent : TEXT, true), new LinearLayout.LayoutParams(0, -2, 1));
                if (sel) {
                    final TextView tag = text("Selected", 10, INK, true);
                    tag.setPadding(dp(8), dp(3), dp(8), dp(3));
                    tag.setBackground(pillDrawable(accent, accent, 10));
                    top.addView(tag);
                }
                card.addView(top);
                final TextView sub = text(c.subtitle, 12, MUTED, false);
                sub.setPadding(0, dp(4), 0, dp(8));
                card.addView(sub);
                for (String b : c.bullets) {
                    final TextView bt = text("\u2022  " + b, 11.5f, TEXT, false);
                    bt.setPadding(0, dp(2), 0, dp(2));
                    card.addView(bt);
                }

                final LinearLayout.LayoutParams clp = landscape
                        ? new LinearLayout.LayoutParams(0, -1, 1)
                        : new LinearLayout.LayoutParams(-1, -2);
                if (landscape && i < cards.size() - 1) clp.setMargins(0, 0, dp(10), 0);
                else if (!landscape) clp.setMargins(0, 0, 0, dp(10));
                cardsWrap.addView(card, clp);
            }
            body.addView(cardsWrap, new LinearLayout.LayoutParams(-1, -2));
        } else if (step == OnboardingModel.STEP_REVIEW) {
            final OnboardingModel.ReviewSummary sum = wizard.reviewSummary();
            final LinearLayout card = new LinearLayout(a);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(dp(16), dp(14), dp(16), dp(14));
            card.setBackground(pillDrawable(CARD, BORDER, 12));

            final String[][] rowsData = {
                    {"PLAYSTYLE PROFILE", sum.playstyleName},
                    {"VISUALS & HD TEXTURES", sum.visualsSummary},
                    {"CONTROLS & AUTO-SOLVE PUZZLES", sum.controlsSummary},
                    {"ACCESSIBILITY", sum.accessibilitySummary},
                    {"AUDIO & QUALITY OF LIFE", sum.audioQolSummary},
            };
            for (String[] rd : rowsData) {
                card.addView(text(rd[0], 10.5f, accent, true));
                final TextView v = text(rd[1], 13, TEXT, false);
                v.setPadding(0, dp(2), 0, dp(10));
                card.addView(v);
            }

            final LinearLayout raBox = new LinearLayout(a);
            raBox.setOrientation(LinearLayout.VERTICAL);
            raBox.setPadding(dp(12), dp(10), dp(12), dp(10));
            raBox.setBackground(pillDrawable(BG, raColor, 10));
            if (sum.raStatus.hardcoreEligible) {
                raBox.addView(text("RetroAchievements: Hardcore Eligible", 14, GOOD, true));
                final TextView msg = text("All gameplay assists and puzzle auto-solves are OFF. Your setup qualifies for RetroAchievements Hardcore mode.", 12, MUTED, false);
                msg.setPadding(0, dp(4), 0, 0);
                raBox.addView(msg);
            } else {
                raBox.addView(text("RetroAchievements: Softcore Mode", 14, WARN, true));
                final StringBuilder sb = new StringBuilder("Switched to Softcore by: ");
                for (int i = 0; i < sum.raStatus.blockingToggles.size(); i++) {
                    if (i > 0) sb.append(", ");
                    sb.append(sum.raStatus.blockingToggles.get(i));
                }
                final TextView msg = text(sb.toString(), 12, TEXT, false);
                msg.setPadding(0, dp(4), 0, 0);
                raBox.addView(msg);
            }
            card.addView(raBox, new LinearLayout.LayoutParams(-1, -2));
            body.addView(card, new LinearLayout.LayoutParams(-1, -2));
        } else {
            final LinearLayout card = new LinearLayout(a);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(dp(14), dp(10), dp(14), dp(10));
            card.setBackground(pillDrawable(CARD, BORDER, 12));

            for (OnboardingModel.ItemView iv : wizard.currentStepItems()) {
                if (iv.desc.isPending()) {
                    pendingRow(card, iv.desc.label, iv.desc.description);
                    continue;
                }
                if (!iv.interactive) {
                    pendingRow(card, iv.desc.label, iv.disabledReason);
                    continue;
                }
                final String lbl = iv.badge.isEmpty() ? iv.desc.label : (iv.desc.label + " [" + iv.badge + "]");
                if (iv.desc.kind == OnboardingModel.KIND_TOGGLE) {
                    toggleRow(card, lbl, iv.chosen != 0, accent, v -> {
                        wizard.adjustFeature(iv.desc.id, 1);
                        host.onRefresh();
                    });
                } else {
                    stepperRow(card, lbl, iv.choices[iv.chosen], accent, () -> {
                        wizard.adjustFeature(iv.desc.id, -1);
                        host.onRefresh();
                    }, () -> {
                        wizard.adjustFeature(iv.desc.id, +1);
                        host.onRefresh();
                    });
                }
                final TextView dtv = text(iv.desc.description, 11, MUTED, false);
                dtv.setPadding(0, 0, 0, dp(6));
                card.addView(dtv);
            }
            body.addView(card, new LinearLayout.LayoutParams(-1, -2));
        }

        sv.addView(body);
        wrap.addView(sv, new LinearLayout.LayoutParams(-1, 0, 1));

        // Footer navigation bar
        final LinearLayout foot = new LinearLayout(a);
        foot.setOrientation(LinearLayout.HORIZONTAL);
        foot.setGravity(Gravity.CENTER_VERTICAL);
        foot.setPadding(0, dp(10), 0, 0);

        if (step == OnboardingModel.STEP_PLAYSTYLE) {
            final TextView skip = chipView(wizard.isRerun() ? "Cancel" : "Skip (Classic)", false, accent,
                    () -> cancelWizard(host));
            foot.addView(skip, new LinearLayout.LayoutParams(-2, dp(40)));
            foot.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1));
            if (wizard.selectedPreset() != OnboardingModel.PRESET_CUSTOM) {
                final TextView cust = chipView("Customize ->", false, accent, () -> {
                    wizard.customizeDetails();
                    host.onRefresh();
                });
                final LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(-2, dp(40));
                clp.setMargins(0, 0, dp(8), 0);
                foot.addView(cust, clp);
                final TextView quick = chipView("Quick Start", true, accent, () -> finishWizardSave(host));
                foot.addView(quick, new LinearLayout.LayoutParams(-2, dp(40)));
            } else {
                final TextView cust = chipView("Configure ->", true, accent, () -> {
                    wizard.customizeDetails();
                    host.onRefresh();
                });
                foot.addView(cust, new LinearLayout.LayoutParams(-2, dp(40)));
            }
        } else if (step == OnboardingModel.STEP_REVIEW) {
            final TextView back = chipView("<- Back", false, accent, () -> {
                wizard.prevStep();
                host.onRefresh();
            });
            foot.addView(back, new LinearLayout.LayoutParams(-2, dp(40)));
            foot.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1));
            final TextView save = chipView("Save & Start Playing", true, accent, () -> finishWizardSave(host));
            foot.addView(save, new LinearLayout.LayoutParams(-2, dp(40)));
        } else {
            final TextView back = chipView("<- Back", false, accent, () -> {
                wizard.prevStep();
                host.onRefresh();
            });
            foot.addView(back, new LinearLayout.LayoutParams(-2, dp(40)));
            foot.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1));
            final TextView next = chipView("Next ->", true, accent, () -> {
                wizard.nextStep();
                host.onRefresh();
            });
            foot.addView(next, new LinearLayout.LayoutParams(-2, dp(40)));
        }
        wrap.addView(foot, new LinearLayout.LayoutParams(-1, -2));
        return wrap;
    }

    // ---- Controller Mapping Dialog (Single source of truth: SharedPreferences PadMap.PREF) --------------------------

    void controls(SharedPreferences p, Runnable back) {
        final PadMap pm = PadMap.parse(p.getString(PadMap.PREF, null));
        final String[] names = PadMap.SLOT_NAMES;
        final String[] items = new String[names.length + 2];
        items[0] = "Preset: Nintendo layout";
        items[1] = "Preset: Xbox layout";
        for (int i = 0; i < names.length; i++) {
            items[i + 2] = names[i] + ": " + PadMap.label(pm.pad[i]);
        }
        dialog().setTitle("Controller mapping").setItems(items, (d, w) -> {
            if (w == 0) {
                ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, PadMap.preset(PadMap.NINTENDO));
                controls(p, back);
            } else if (w == 1) {
                ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, PadMap.preset(PadMap.XBOX));
                controls(p, back);
            } else {
                final int ds = w - 2;
                final AlertDialog wait = dialog().setTitle("Bind " + names[ds])
                        .setMessage("Press the controller button to bind to " + names[ds] + ".")
                        .setNegativeButton("Cancel", (dd, ww) -> controls(p, back))
                        .create();
                wait.setOnKeyListener((dd, keyCode, ev) -> {
                    if (ev.getAction() != KeyEvent.ACTION_DOWN) return false;
                    final String padBtn = PadMap.fromKeyCode(keyCode);
                    if (padBtn == null) return false;
                    pm.bind(ds, padBtn);
                    ScopedPrefs.putEveryGame(a, registry, PadMap.PREF, pm.toString());
                    wait.dismiss();
                    controls(p, back);
                    return true;
                });
                wait.show();
            }
        }).setPositiveButton("Done", (d, w) -> back.run()).setOnCancelListener(d -> back.run()).show();
    }

    // ---- Shared Utilities (used by GameMenu & NtrLauncherActivity) --------------------------------------------------

    private static final String[] USA_LANG_VALUES = {"auto", "en", "fr", "es"};
    private static final String[] USA_LANG_LABELS = {"Auto (system)", "English", "Fran\u00e7ais", "Espa\u00f1ol"};
    private static final String[] EUR_LANG_VALUES = {"auto", "en", "fr", "de", "it", "es"};
    private static final String[] EUR_LANG_LABELS = {"Auto (system)", "English", "Fran\u00e7ais", "Deutsch", "Italiano", "Espa\u00f1ol"};

    static boolean isEuropeRom(File filesDir, String romRelPath, String europeGameCode) {
        if (europeGameCode == null || europeGameCode.length() < 4) return false;
        final File rom = new File(filesDir, romRelPath);
        if (!rom.isFile() || rom.length() < 16) return false;
        try (FileInputStream in = new FileInputStream(rom)) {
            final byte[] head = new byte[16];
            if (in.read(head) < 16) return false;
            return new String(head, 12, 4, StandardCharsets.US_ASCII).equals(europeGameCode);
        } catch (IOException e) {
            return false;
        }
    }

    private static int langIndex(String[] values, String code) {
        for (int i = 0; i < values.length; i++) if (values[i].equals(code)) return i;
        return 0;
    }

    static String summary(SharedPreferences p, boolean gpuDefault) {
        final boolean gpu = p.getBoolean("gpu", gpuDefault);
        final int scale = p.getInt("scale", 2) >= 4 ? 4 : 2;
        final int sf = ScopedPrefs.getScreenFilter(p);
        return (gpu ? "OpenGL " + scale + "\u00d7" : "Software")
                + (sf > 0 ? ", " + ScopedPrefs.SCREEN_FILTER_NAMES[sf]
                          : (p.getBoolean("smooth", false) ? ", smooth" : ""))
                + (p.getBoolean("wide", false) && gpu ? ", wide" : "");
    }

    boolean hasCustomBackground() { return new File(filesDir(), BG_FILE).isFile(); }

    void clearBackground() { new File(filesDir(), BG_FILE).delete(); }

    void pickBackground() {
        final Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("image/*");
        a.startActivityForResult(i, REQUEST_BACKGROUND);
    }

    String importBackground(Uri uri) {
        final File dst = new File(filesDir(), BG_FILE), tmp = new File(filesDir(), BG_FILE + ".tmp");
        try (InputStream in = a.getContentResolver().openInputStream(uri)) {
            if (in == null) return "Could not open that file.";
            final File parent = dst.getParentFile();
            if (parent != null) parent.mkdirs();
            try (OutputStream out = new FileOutputStream(tmp)) {
                final byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            }
            if (BitmapFactory.decodeFile(tmp.getAbsolutePath()) == null) {
                tmp.delete();
                return "That file is not a picture the phone can read.";
            }
            if (!tmp.renameTo(dst)) {
                tmp.delete();
                return "Could not save the background.";
            }
            return null;
        } catch (IOException e) {
            tmp.delete();
            return "Could not read that file: " + e.getMessage();
        }
    }

    private static String stamp(File f) {
        return LauncherUx.fileStamp(f.getAbsolutePath(), f.isFile() ? f.lastModified() : 0,
                f.isFile() ? f.length() : 0);
    }

    /** Hero art, in order: the player's custom background, then (opt-in, per game) the bottom
     *  screen of their own resume picture, then the original scene, then the old cover. The
     *  newest picture written with this resume state wins, a tie to the dedicated bottom
     *  capture; a corrupt, blank, stale or stateless picture falls back to the scene. Cached
     *  per game, keyed by every candidate file's path|mtime|size, so returning from a game
     *  always shows the picture that quit just wrote. */
    private Art loadArt(GameConfig g) {
        final File bg = new File(GameRegistry.filesDir(a, g), BG_FILE);
        final SharedPreferences ux = uxPrefs();
        final String pictureKey = LauncherUx.continuePictureKey(g.gameId);
        final boolean wantPicture = ux.contains(pictureKey) ? ux.getBoolean(pictureKey, false)
                : ux.getBoolean(LauncherUx.KEY_CONTINUE_PICTURE, false);
        final File state = new File(GameRegistry.filesDir(a, g), "states/resume.state");
        final File bottom = new File(GameRegistry.filesDir(a, g), "states/resume_bottom.png");
        final File both = new File(GameRegistry.filesDir(a, g), "states/resume.png");
        final String key = wantPicture + "|" + stamp(bg) + "|" + stamp(state) + "|" + stamp(bottom)
                + "|" + stamp(both);
        Art art = artByGame.get(g.gameId);
        if (art != null && key.equals(art.key)) return art;
        art = new Art();
        art.key = key;
        if (bg.isFile()) art.bitmap = BitmapFactory.decodeFile(bg.getAbsolutePath());
        if (art.bitmap == null && wantPicture) {
            final int which = LauncherUx.chooseContinuePicture(state.isFile() ? state.lastModified() : 0,
                    bottom.isFile() ? bottom.lastModified() : 0, both.isFile() ? both.lastModified() : 0);
            final File picture = which == 1 ? bottom : which == 2 ? both : null;
            if (picture != null) {
                final Bitmap full = BitmapFactory.decodeFile(picture.getAbsolutePath());
                if (full != null && full.getWidth() > 0 && full.getHeight() > 0) {
                    final int top = LauncherUx.bottomTop(full.getWidth(), full.getHeight(), which == 1);
                    final Bitmap crop = top > 0 ? Bitmap.createBitmap(full, 0, top, full.getWidth(), full.getHeight() - top) : full;
                    final int n = 16, px[] = new int[n * n];
                    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++)
                        px[y * n + x] = crop.getPixel(Math.min(crop.getWidth() - 1, x * crop.getWidth() / n),
                                Math.min(crop.getHeight() - 1, y * crop.getHeight() / n));
                    if (!LauncherUx.blankish(px)) { art.bitmap = crop; art.cont = true; }
                }
            }
        }
        if (art.bitmap == null) {
            int id = a.getResources().getIdentifier("scene_" + g.gameId, "drawable", a.getPackageName());
            if (id == 0) id = a.getResources().getIdentifier("cover_" + g.gameId, "drawable", a.getPackageName());
            if (id == 0) id = a.getResources().getIdentifier("launcher_cover", "drawable", a.getPackageName());
            if (id != 0) art.bitmap = BitmapFactory.decodeResource(a.getResources(), id);
        }
        artByGame.put(g.gameId, art);
        return art;
    }

    private Bitmap loadCoverOrBackground() {
        final Art art = loadArt(cfg);
        artIsContinue = art.cont;
        return art.bitmap;
    }

    AlertDialog.Builder dialog() {
        return new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert);
    }

    TextView text(String s, float sp, int color, boolean bold) {
        final TextView t = new TextView(a);
        t.setText(s);
        t.setTextColor(color);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    private TextView chipView(String label, boolean active, int accent, Runnable onClick) {
        final TextView t = text(label, 12, active ? INK : TEXT, active);
        t.setGravity(Gravity.CENTER);
        t.setPadding(dp(12), dp(6), dp(12), dp(6));
        t.setBackground(pillDrawable(active ? accent : BG, active ? accent : BORDER, 8));
        t.setFocusable(true);
        t.setClickable(true);
        t.setOnClickListener(v -> onClick.run());
        return t;
    }

    private Drawable pillDrawable(int fill, int stroke, float radiusDp) {
        final GradientDrawable normal = new GradientDrawable();
        normal.setColor(fill);
        normal.setStroke(dp(1), stroke);
        normal.setCornerRadius(dp(radiusDp));

        final GradientDrawable focused = new GradientDrawable();
        focused.setColor(fill == Color.TRANSPARENT ? CARD_HOVER : fill);
        focused.setStroke(dp(2), TEXT);
        focused.setCornerRadius(dp(radiusDp));

        final StateListDrawable sld = new StateListDrawable();
        sld.addState(new int[] {android.R.attr.state_focused}, focused);
        sld.addState(new int[0], normal);
        return sld;
    }

    private static int blendAlpha(int fg, int bg, int alpha) {
        final int a = alpha & 0xFF;
        final int r = ((Color.red(fg) * a) + (Color.red(bg) * (255 - a))) / 255;
        final int g = ((Color.green(fg) * a) + (Color.green(bg) * (255 - a))) / 255;
        final int b = ((Color.blue(fg) * a) + (Color.blue(bg) * (255 - a))) / 255;
        return Color.rgb(r, g, b);
    }

    // ---- Styled Build Progress Dialog --------------------------------------------------------------------------------

    static final class BuildDialog {
        final AlertDialog dialog;
        private final TextView stageView;
        private final TextView pctView;
        private final TextView timeView;
        private final BuildProgressView bar;
        private final LinearLayout[] stagePills;
        private final View[] stageDots;
        private final TextView[] stageLabels;
        private final int accent;
        private final LauncherLook look;

        BuildDialog(AlertDialog dialog, TextView stageView, TextView pctView, TextView timeView,
                    BuildProgressView bar, LinearLayout[] stagePills, View[] stageDots,
                    TextView[] stageLabels, int accent, LauncherLook look) {
            this.dialog = dialog;
            this.stageView = stageView;
            this.pctView = pctView;
            this.timeView = timeView;
            this.bar = bar;
            this.stagePills = stagePills;
            this.stageDots = stageDots;
            this.stageLabels = stageLabels;
            this.accent = accent;
            this.look = look;
        }

        boolean isShowing() { return dialog.isShowing(); }

        void dismiss() { dialog.dismiss(); }

        void update(int stageIndex, String stageLabel, int percent, long elapsedSec) {
            final int p = Math.max(0, Math.min(100, percent));
            stageView.setText(stageLabel);
            pctView.setText(p + "%");
            timeView.setText(String.format(Locale.US, "%d:%02d", elapsedSec / 60, elapsedSec % 60));
            bar.setTargetProgress(p);
            for (int i = 0; i < stagePills.length; i++) {
                final boolean isDone = i < stageIndex;
                final boolean isActive = i == stageIndex;
                final GradientDrawable bg = new GradientDrawable();
                bg.setColor(isActive ? blendAlpha(accent, CARD, 36) : RAIL);
                bg.setStroke(look.dp(1), isActive ? blendAlpha(accent, CARD, 150) : BORDER);
                bg.setCornerRadius(look.dp(8));
                stagePills[i].setBackground(bg);

                final GradientDrawable dot = new GradientDrawable();
                dot.setShape(GradientDrawable.OVAL);
                dot.setColor(isDone ? GOOD : isActive ? accent : DIM);
                stageDots[i].setBackground(dot);
                stageLabels[i].setTextColor(isDone || isActive ? TEXT : DIM);
            }
        }
    }

    BuildDialog showBuildDialog(String title, String compilerTag, String footerNote, int accent) {
        final LinearLayout card = new LinearLayout(a);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(20), dp(18), dp(20), dp(18));
        final GradientDrawable cardBg = new GradientDrawable();
        cardBg.setColor(CARD);
        cardBg.setStroke(dp(1), BORDER);
        cardBg.setCornerRadius(dp(14));
        card.setBackground(cardBg);

        // Header: title + compiler tag pill
        final LinearLayout hdr = new LinearLayout(a);
        hdr.setOrientation(LinearLayout.HORIZONTAL);
        hdr.setGravity(Gravity.CENTER_VERTICAL);
        final TextView titleV = text(title, 16, TEXT, true);
        hdr.addView(titleV, new LinearLayout.LayoutParams(0, -2, 1));
        if (compilerTag != null && !compilerTag.isEmpty()) {
            final TextView tag = text(compilerTag, 11, accent, true);
            tag.setPadding(dp(10), dp(4), dp(10), dp(4));
            final GradientDrawable tagBg = new GradientDrawable();
            tagBg.setColor(RAIL);
            tagBg.setStroke(dp(1), blendAlpha(accent, CARD, 130));
            tagBg.setCornerRadius(dp(12));
            tag.setBackground(tagBg);
            hdr.addView(tag);
        }
        card.addView(hdr);

        // 3-stage pills: Recompile -> Compile -> Link
        final String[] names = {"Recompile", "Compile", "Link"};
        final LinearLayout stageRow = new LinearLayout(a);
        stageRow.setOrientation(LinearLayout.HORIZONTAL);
        final LinearLayout[] pills = new LinearLayout[3];
        final View[] dots = new View[3];
        final TextView[] labels = new TextView[3];
        for (int i = 0; i < 3; i++) {
            final LinearLayout pill = new LinearLayout(a);
            pill.setOrientation(LinearLayout.HORIZONTAL);
            pill.setGravity(Gravity.CENTER_VERTICAL);
            pill.setPadding(dp(10), dp(6), dp(10), dp(6));

            final View dot = new View(a);
            final LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(dp(7), dp(7));
            dlp.setMargins(0, 0, dp(6), 0);
            pill.addView(dot, dlp);

            final TextView lbl = text(names[i], 11, DIM, true);
            pill.addView(lbl);

            pills[i] = pill;
            dots[i] = dot;
            labels[i] = lbl;

            final LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(0, -2, 1);
            if (i < 2) plp.setMargins(0, 0, dp(6), 0);
            stageRow.addView(pill, plp);
        }
        final LinearLayout.LayoutParams srlp = new LinearLayout.LayoutParams(-1, -2);
        srlp.setMargins(0, dp(14), 0, dp(14));
        card.addView(stageRow, srlp);

        // Stage label + percentage + elapsed timer
        final LinearLayout info = new LinearLayout(a);
        info.setOrientation(LinearLayout.HORIZONTAL);
        info.setGravity(Gravity.CENTER_VERTICAL);
        final TextView stageV = text("Recompiling your ROM\u2026", 13, TEXT, false);
        final TextView pctV = text("0%", 14, accent, true);
        final TextView timeV = text("0:00", 12, MUTED, false);
        pctV.setPadding(dp(8), 0, dp(8), 0);
        info.addView(stageV, new LinearLayout.LayoutParams(0, -2, 1));
        info.addView(pctV);
        info.addView(timeV);
        card.addView(info);

        // Animated progress bar
        final BuildProgressView bar = new BuildProgressView(a, accent, dp(1));
        final LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(-1, dp(12));
        blp.setMargins(0, dp(10), 0, 0);
        card.addView(bar, blp);

        if (footerNote != null && !footerNote.isEmpty()) {
            final TextView noteV = text(footerNote, 11, MUTED, false);
            noteV.setPadding(0, dp(12), 0, 0);
            card.addView(noteV);
        }

        final AlertDialog dlg = dialog().setView(card).setCancelable(false).create();
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
        }
        dlg.show();
        final BuildDialog bd = new BuildDialog(dlg, stageV, pctV, timeV, bar, pills, dots, labels, accent, this);
        bd.update(0, "Recompiling your ROM\u2026", 0, 0);
        return bd;
    }

    private static final class BuildProgressView extends View {
        private final int accent;
        private final float densityPx;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF rect = new RectF();
        private final RectF fillRect = new RectF();
        private float targetPct = 0f;
        private float smoothPct = 0f;

        BuildProgressView(Context ctx, int accent, float densityPx) {
            super(ctx);
            this.accent = accent;
            this.densityPx = Math.max(1f, densityPx);
        }

        void setTargetProgress(int pct) {
            final float clamped = Math.max(0f, Math.min(100f, pct));
            if (clamped < smoothPct - 5f) smoothPct = clamped;
            targetPct = clamped;
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            final float w = getWidth(), h = getHeight();
            if (w <= 0 || h <= 0) return;
            final float r = h * 0.5f;

            // Smooth interpolation
            final float diff = targetPct - smoothPct;
            if (Math.abs(diff) <= 0.15f) smoothPct = targetPct;
            else smoothPct += diff * 0.18f;

            // Track
            rect.set(0, 0, w, h);
            paint.setShader(null);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(BG);
            canvas.drawRoundRect(rect, r, r, paint);

            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(densityPx);
            paint.setColor(BORDER);
            canvas.drawRoundRect(rect, r, r, paint);
            paint.setStyle(Paint.Style.FILL);

            final long now = System.currentTimeMillis();
            if (smoothPct < 1.5f) {
                final float segW = w * 0.28f;
                final float t = (float) (0.5 - 0.5 * Math.cos(now * 0.0042));
                final float sx = t * (w - segW);
                fillRect.set(sx, densityPx, sx + segW, h - densityPx);
                paint.setColor(accent);
                canvas.drawRoundRect(fillRect, r, r, paint);
            } else {
                final float fw = Math.min(w, Math.max(h, w * smoothPct / 100f));
                fillRect.set(0, 0, fw, h);
                paint.setColor(accent);
                canvas.drawRoundRect(fillRect, r, r, paint);

                // Sliding shimmer highlight
                final float phase = (now % 1600L) / 1600f;
                final float sheenW = 64f * densityPx;
                final float sx = -sheenW + phase * (fw + sheenW * 2f);
                paint.setShader(new LinearGradient(sx, 0, sx + sheenW, 0,
                        new int[] {0x00FFFFFF, 0x44FFFFFF, 0x00FFFFFF}, null, Shader.TileMode.CLAMP));
                canvas.drawRoundRect(fillRect, r, r, paint);
                paint.setShader(null);
            }
            postInvalidateOnAnimation();
        }
    }
}
