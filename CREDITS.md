# About Phantom Tracks

Phantom Tracks brings two Nintendo DS adventures to modern screens in one launcher. Each game is built on your own
device from your own copy. No game code, art, music or other game data comes with this program, and anything you
build from your copy should stay yours.

This is an unofficial fan project. It is not made by, affiliated with or endorsed by Nintendo.

## Project and main development

- [dguillot-gh](https://github.com/dguillot-gh): creator and maintainer, the shared engine, both games, and most
  of everything else.
- Real-time lighting by [dguillot-gh](https://github.com/dguillot-gh).

## Contributors

- [Eladerino](https://github.com/Eladerino): performance work, controller and touch controls, menus, the
  launcher features, and the Switch port.
- [chouette-cc](https://github.com/chouette-cc): language selection, European release support, HD dialogue text,
  and achievements.
- [Krutonium](https://github.com/Krutonium): Linux and Nix builds, and button-controls ROM support.
- [CyrosX](https://github.com/CyrosX): macOS support and the unified build workflows.
- [Juevan](https://github.com/Juevan): Brazilian Portuguese release support, subtitles, and HD text fixes.
- [alvarosanes](https://github.com/alvarosanes): smooth 3D at a real 120 Hz on Android, picture fixes in both games,
  and the European Phantom Hourglass improvements.
- [LinkFarore](https://github.com/LinkFarore): the controller's shop selector, the gold ring round on-screen
  choices, pushing and pulling blocks, action prompts, and Phantom Zelda's targets.
- [jeremie84tr](https://github.com/jeremie84tr): smoother 3D motion, cinema bars and depth of field, steadier
  textures, and Intel Mac support.
- [Vizpok](https://github.com/Vizpok): a lot of PC improvement work, still being ported over.

## Playtesters

They played test builds and told us what was wrong:

- Crasben
- Funky Monky

## Built on earlier work

- [JonathanDC64](https://github.com/JonathanDC64)'s
  [FFCCEOT-Recomp](https://github.com/JonathanDC64/FFCCEOT-Recomp), whose game-agnostic recompiler and DS runtime
  this engine grew from.
- [Shabbypenguin](https://github.com/Shabbypenguin)'s
  [Four Swords Recomp](https://github.com/Shabbypenguin/FSAE-Recomp) and
  [ntr-recomp-dsi](https://github.com/Shabbypenguin/ntr-recomp-dsi), the origin of our recompiled ARM7 (the DS's
  second processor) and of our own event scheduler and SPI bus.
- [LinkFarore](https://github.com/LinkFarore)'s [PH-PC-Recomp](https://github.com/LinkFarore/PH-PC-Recomp) and
  [ST-PC-Recomp](https://github.com/LinkFarore/ST-PC-Recomp), an inspiration for this project and the origin of
  a long list of features and methods, credited part by part in the NOTICE files.
- The [zeldaret/ph](https://github.com/zeldaret/ph) and [zeldaret/st](https://github.com/zeldaret/st) decompilation
  projects, for names and other facts.
- [melonDS](https://github.com/melonDS-emu/melonDS), for the parts of the DS that are not recompiled.

## Open source parts

TinyCC, LLVM clang and lld, SDL, stb, font8x8, hqx, Hyllian's xBR work, Morgan McGuire and Mara Gagiu's MMPX, nagadomi's waifu2x, the Inter and RocknRoll One fonts, and Kenney's Input Prompts.
Android and Windows compiler builds also use work from Termux and llvm-mingw, with libxml2, zlib, Zstandard, libffi
and GNU libiconv.

Phantom Tracks is free software under GPL-3.0. The [LICENSE](LICENSE), [NOTICE.md](NOTICE.md),
[games/ph/NOTICE.md](games/ph/NOTICE.md) and [games/st/NOTICE.md](games/st/NOTICE.md) files list every part, where
it came from, and its licence. That detailed list is kept in one place, so it stays true.

Thank you to everyone who tested builds, reported bugs, and told us plainly when something felt wrong.
