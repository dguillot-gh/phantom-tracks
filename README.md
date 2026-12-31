# Phantom Tracks

[![Release build](https://github.com/dguillot-gh/phantom-tracks/actions/workflows/build-suite.yml/badge.svg?event=push)](https://github.com/dguillot-gh/phantom-tracks/actions/workflows/build-suite.yml)
[![Tests](https://github.com/dguillot-gh/phantom-tracks/actions/workflows/build-tools.yml/badge.svg?branch=main)](https://github.com/dguillot-gh/phantom-tracks/actions/workflows/build-tools.yml)
[![Latest release](https://img.shields.io/github/v/release/dguillot-gh/phantom-tracks?label=release)](https://github.com/dguillot-gh/phantom-tracks/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/dguillot-gh/phantom-tracks/total?label=downloads)](https://github.com/dguillot-gh/phantom-tracks/releases)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux%20%7C%20Android-blue)](https://github.com/dguillot-gh/phantom-tracks/releases/latest)
[![Open issues](https://img.shields.io/github/issues/dguillot-gh/phantom-tracks)](https://github.com/dguillot-gh/phantom-tracks/issues)
[![License](https://img.shields.io/github/license/dguillot-gh/phantom-tracks)](LICENSE)
[![Discord](https://img.shields.io/badge/Discord-join-5865F2?logo=discord&logoColor=white)](https://discord.gg/DAjg98HDd)

Native ports of the two Nintendo DS Zelda games, **The Legend of Zelda: Phantom Hourglass** and **The Legend of
Zelda: Spirit Tracks**, to Windows, macOS (native Metal), Linux and Android, on one shared engine. Each game's ARM9 code is
statically recompiled to C and compiled ahead of time instead of emulated; the rest of the DS comes from
[melonDS](https://github.com/melonDS-emu/melonDS).

**Download:** the latest [release](https://github.com/dguillot-gh/phantom-tracks/releases/latest):
`PhantomTracks.exe` (Windows), `PhantomTracks.app` (macOS, built from source with native Metal), `PhantomTracks-x86_64.AppImage` (Linux) or `PhantomTracks.apk` (Android). How to
install, and how to start a game straight from a shortcut or a frontend: [suite/README.md](suite/README.md).

Phantom Tracks - Discord - [https://discord.gg/DAjg98HDd](https://discord.gg/q6HpfjTBxN)

> **No game data is included.** Each game is built from your own dump, on your own PC or phone. The downloads contain
> only the program. If you build a game yourself, please don't share what you make: that game folder and APK contain
> the game.

## The games

**Phantom Tracks** runs both games from one launcher, on Windows, macOS, Linux and Android. Each game is optional, and
each keeps its own saves and save states (under `games/ph/` and `games/st/` in the data folder).

| Game | Code | Docs |
|---|---|---|
| Phantom Hourglass | [`games/ph`](games/ph/) | [games/ph/README.md](games/ph/README.md) |
| Spirit Tracks | [`games/st`](games/st/) | [games/st/README.md](games/st/README.md) |
| The launcher | [`suite`](suite/) | [suite/README.md](suite/README.md) |

**The standalone apps are retired.** Phantom Hourglass and Spirit Tracks no longer get their own app; their last
releases are [Phantom Hourglass v0.5.3](https://github.com/dguillot-gh/phantom-tracks/releases/tag/ph-v0.5.3) and
[Spirit Tracks v0.6.3](https://github.com/dguillot-gh/phantom-tracks/releases/tag/st-v0.6.3). To bring your ROM,
saves and settings over, see "Coming from the standalone apps?" in the
[v0.1.0 release notes](https://github.com/dguillot-gh/phantom-tracks/releases/tag/suite-v0.1.0).

## Controls

What the keyboard, mouse and gamepad do on PC, in both games: [docs/CONTROLS.md](docs/CONTROLS.md).

## The repository

```
engine/        what both games share: the runtime, the recompiler, melonDS and the other third-party code, the
               program's shared frontend files (renderer, menu, input, launcher), the shared Android :engine
               library module (engine/android/), the build CLI, tools and tests
games/ph/      Phantom Hourglass: its game.json, recompiler configs, game code (ph_*), thin Android app (:app), tests, docs
games/st/      Spirit Tracks: the same for Spirit Tracks (st_*)
suite/         Phantom Tracks universal launcher (PC & Android), bundling both games optionally with isolated data
docs/          the controls (CONTROLS.md) and the plan that brought the two projects together (ENGINE-PLAN.md)
```

Build a game from its folder (the engine comes along):

```text
python3 games/ph/scripts/build.py build --rom "/path/to/your dump.nds" --tests
python3 games/st/scripts/build.py build --rom "/path/to/your dump.nds" --tests
```

or with CMake directly: `cmake --preset release` in `games/ph` or `games/st`.

## Credits

The people behind Phantom Tracks, the earlier work it grew from, and its open source parts are listed in
[CREDITS.md](CREDITS.md), and on the launcher's About page.

## License

GPL-3.0 ([LICENSE](LICENSE)). Each game's NOTICE.md lists the third-party code and where its parts came from.
