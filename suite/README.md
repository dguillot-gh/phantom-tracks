# Phantom Tracks — Universal Launcher

One app for **The Legend of Zelda: Phantom Hourglass** and **The Legend of Zelda: Spirit Tracks** on Windows, macOS (native Metal), Linux, and Android. Each game is optional: install only the game(s) you own a ROM for, while keeping each game's saves, save states, and runtime process isolated.

> **No game data is included.** Each game is compiled from your own `.nds` dump on your own PC or phone.

## Download and Play

### Windows
1. Download `PhantomTracks.exe` (one file: both games' programs are inside it).
2. Run it.
3. Pick **PH** or **ST** on the left rail, click **INSTALL** (or drag and drop your `.nds` ROM onto the window), wait for the first-run build, and click **PLAY**.

### Linux (`x86_64`)
1. Download `PhantomTracks-x86_64.AppImage` and make it executable (`chmod +x PhantomTracks-x86_64.AppImage`).
2. Run it, select **PH** or **ST**, pick or drop your `.nds` ROM, and play.

### macOS (Apple Silicon & Intel, native Metal)
1. Build the app bundle (`PhantomTracks.app`):
   ```sh
   python3 suite/scripts/build.py pc --tests --with-runtimes --stage-dir suite/out/macos
   ```
2. Open `suite/out/macos/PhantomTracks.app`, select **PH** or **ST**, pick or drop your `.nds` ROM, and play.
   - Uses native Apple Metal (no deprecated `OpenGL.framework`), Cocoa file panels, `NSURLSession`, and CoreAudio/GameController via SDL3.
   - Compiles game modules with system Apple Clang (`-O2`) when Xcode Command Line Tools are installed, falling back to embedded TinyCC Mach-O otherwise.
   - Data lives in `~/Library/Application Support/PhantomTracks/games/<ph|st>/`.
   - For portable mode, place `portable.txt` next to `PhantomTracks.app` so data is kept in `data/` beside it.

### Android
1. Install `PhantomTracks.apk`.
2. Switch between **Phantom Hourglass** and **Spirit Tracks** at the top of the launcher.
3. Tap **Choose game ROM (.nds)…** for the game(s) you own and build on-device.

## Moving Existing Installs (One-Time Migration)

- **PC (Windows / Linux)**: On first launch, `PhantomTracks` checks for existing standalone data folders (`%APPDATA%\PH-Recomp\PhantomHourglass`, `%APPDATA%\ST-Recomp\SpiritTracks`, or `~/.local/share/...`) and offers a one-click **Import existing** copy (non-destructive: your standalone installs continue to work).
- **Android**:
  - If your standalone app and `PhantomTracks` share the same signing key, tap **Move from standalone app** inside `PhantomTracks` to copy saves, save states, settings, and ROM directly.
  - If signing keys differ, tap **Move to suite** in the standalone PH/ST app to export a `.zip` save bundle (saves, states, and settings — never the ROM), then tap **Move from standalone app → Import .zip bundle…** in `PhantomTracks` and pick your `.nds` ROM.

## Command Line

Start one game or the other from a terminal or a shortcut, or install and build without the window:

```
PhantomTracks --game st --continue        continue Spirit Tracks where you left off
PhantomTracks --game ph --start           start Phantom Hourglass at its title screen
PhantomTracks --game st                   open the launcher on Spirit Tracks
PhantomTracks --install path/to/rom.nds   install a ROM and build it, in the terminal
PhantomTracks --game st --rebuild         build the installed game again
PhantomTracks --list                      the games, whether each is ready, and the data folder
PhantomTracks --help                      every option, and the exit codes
```

Anything after `--` goes to the game: `PhantomTracks --game st --continue -- --fullscreen`. A game that needs building first is built on the usual progress screen and then started. On Windows, `PhantomTracks.exe` is a windowed program, so `cmd` does not wait for it: use `start /wait PhantomTracks.exe --list` to see the output before the prompt returns.

On Android, the same with `adb`: `adb shell am start -n com.phantomtracks.app/.LauncherActivity --es game st --ez continue true` (or `--ez start true`).

## Launch Options (Linux)

**Settings > Advanced > Launch options** starts the selected game through another program, as Steam's launch options do. `%command%` stands for the game:

```
obs-gamecapture %command%        capture the game in OBS with obs-vkcapture
MANGOHUD=1 %command%             set an environment variable for the game
```

Each game has its own, and `--game st --continue` and `--start` use them too. Without `%command%`, options that begin with `-` are given to the game, and anything else goes in front of it. The line is run by `/bin/sh`, so a program it names must be installed on your system. Windows and Android don't have this setting.

## Data Isolation

- **PC**: `%APPDATA%\PhantomTracks\games\<ph|st>\` (Windows), `~/Library/Application Support/PhantomTracks/games/<ph|st>/` (macOS), or `~/.local/share/PhantomTracks/games/<ph|st>/` (Linux), with shared display defaults in `shared.ini`.
- **PC, portable**: with a file named `portable.txt` next to `PhantomTracks.exe` (`PhantomTracks.app` on macOS, or the `.AppImage` on Linux), everything goes in `data/` beside it instead, so the whole install can live on a USB stick or another drive. **Settings > Files > Portable copy > Make portable** does it for you: it copies your games, saves and settings there (the per-user copy stays) and restarts. If the portable folder already has saves in it, it asks which copy to use first, and files it replaces are set aside in `portable-backup/`, never lost. A new portable copy on a PC that already has Phantom Tracks offers the same copy on first start, and a copy that did not finish is offered again. `--data-dir <folder>` overrides both.
- **Android**: `files/games/<ph|st>/` inside `com.phantomtracks.app`, with each game running in its own `:game` process.
- **Uninstalling a game**: removes the ROM and compiled game module while keeping your saves and save states unless you explicitly choose to delete them.

## Building from Source

```powershell
# PC (from VS x64 Developer Command Prompt)
py -3.15 suite/scripts/build.py pc --tests --with-runtimes

# Android (.test package for side-by-side testing)
py -3.15 suite/scripts/build.py android --task assembleDebug --test-suffix
```
