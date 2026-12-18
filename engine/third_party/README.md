# Third-party components

Each component keeps its own licence.

| Component | How | Use | Licence |
|---|---|---|---|
| [melonDS](https://github.com/melonDS-emu/melonDS) | submodule `third_party/melonDS`, pinned; core and renderers only (no JIT, no frontend), patched at configure time by `third_party/CMakeLists.txt` (from FFCCEOT-Recomp) | Hardware model: ARM7, GPU, SPU, timers, DMA, cart, SPI, RTC, Wi-Fi, microphone; software renderer; ARMv5 interpreter fallback | GPL-3.0 |
| [SDL3](https://github.com/libsdl-org/SDL) | fetched by CMake (`release-3.4.22`), static | Window, input, audio | zlib |
| teakra, glad | bundled inside the melonDS tree and built from it | DSP emulation (DSi), OpenGL loader | MIT (teakra), MIT/public domain (glad); see each directory |

`compat/` holds small build shims for compiling the melonDS core with clang-cl/MSVC (from FFCCEOT-Recomp).

Developer-only, not in the build: the [zeldaret/ph](https://github.com/zeldaret/ph) and
[zeldaret/st](https://github.com/zeldaret/st) decomps' dsd configurations are the sources of
`games/ph/frontend/config/azee/functions.txt` and `games/st/frontend/config/bk*/functions.txt` (addresses, sizes and
names only), imported with `tools/import_dsd.py`. Last brought up to date on 2026-12-18: Spirit Tracks from zeldaret/st
commit aba915a (2026-12-17), about 300 functions newly named and 300 renamed in each release, and three boundary fixes in
each (a 4-byte piece joined to the function before it at 0x0202A2A8 and in ov031, a 20-byte one at 0x0203D230 dropped,
and ov045's `LinkStateGrabbed` function split in two; no hook or region is at any of them); Phantom Hourglass from
zeldaret/ph commit f0799bd (2026-10-09), unchanged.
