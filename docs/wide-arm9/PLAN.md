# Widescreen, test harness and leaving melonDS

A phased plan for bringing over what LinkFarore's PH-PC-Recomp and ST-PC-Recomp teams sent us (widescreen methods
and recompiled-ARM9 lessons), sorting out the open pull requests, and then replacing melonDS piece by piece so the
games become a true recompilation: our own code for everything the DS does, not only the ARM9. Written 2026-12-19
against `main` at `bdc0bbb`; rewritten the same day after the real-game benchmark (`BENCHMARKS.md`) and the owner's
decision to leave melonDS.

Each phase is run by its own session. A session does one phase, opens draft PRs, writes a hand-off file, and starts
the next session from that file (see "How a phase ends").

## Sources

- The three notes they sent, kept as received in `docs/wide-arm9/notes/`:
  `widescreen-and-arm9.md`, `ph-notes.md`, `st-notes.md`.
- Their code: `https://github.com/LinkFarore/PH-PC-Recomp` (public, GPL-2.0-or-later; it holds both games' runtime).
  Read at commit `0128768` (v0.9.9). Clone it read-only next to this repo. Files worth knowing:
  `runtime/src/gpu3d.c`, `gpu2d.c`, `gl3d.c`, `hle_wide.c`, `single.c`, `assist.c`, `assist_st.c`, `dispatch.c`,
  `threads.c`, `interp9.c`, `armcore.c`, `arm7.c`, `recomp/*.py`, `recomp/hle*.txt`, `tools/harness/`, `tools/rev1/`,
  `tests/difftest.py`, `docs/TECHNICAL.md`.
- Ours: the melonDS patches in `engine/third_party/CMakeLists.txt` (called CML below), `engine/runtime/src`,
  `engine/recompiler`, `engine/frontend/src`, `games/*/frontend`.

## Decisions (the owner's answers, 2026-12-19)

1. **End goal: a true recomp, without melonDS.** Our own code for every part of the DS the games use: the hardware
   (DMA, timers, interrupts, cartridge, clock, save chip), the 2D and 3D renderers, the ARM7 and sound. melonDS stays
   only in a reference build that the new pieces are compared with. This is `ENGINE-PLAN.md` Phase 6, brought forward
   to start after the test harness instead of after 1.0.0. (Decided 2026-12-19, replacing "their renderer beside
   melonDS".)
2. **Their code is a starting point, not a drop-in.** Their `gpu2d`/`gpu3d`/`gl3d`, `arm7`/`armcore`, `spu`,
   `dmatimer`, `io9` and `ipc_card` may be taken (GPL-2.0-or-later into GPL-3.0, credited), but rebuilt to our rules:
   ARM64 and GLES as well as x86-64 and desktop GL, and the 2D composed on the graphics card. Their 2D is composed on
   the processor, which forces a read-back of the HD 3D picture every frame (about 4 ms at 4x); that is the main reason
   they are 1.5 to 1.9 times slower than us in play (`BENCHMARKS.md`). Taking their design whole would make us slower
   and break Android.
3. **The benchmark question is answered.** Real-game numbers from the owner's PC (`BENCHMARKS.md`, 2026-12-19) replace
   the old synthetic Phase 3. More measuring happens inside each phase: every new piece is timed against melonDS's
   before it becomes the default. No game data is committed; sessions in the cloud still never ask for a ROM.
4. **Phones first, PC second** when judging whether a change is worth it. Their code is x86-64 and desktop OpenGL
   today, so the cost of ARM64 and GLES counts.
5. **Open PRs:** rebuild the combined test branch (#278, `test/preview`) with every open PR except the superseded
   ones. It is a test bed only. New work still branches from `main` and targets `main`, one draft PR per item.
6. **Fix now on the melonDS path:** the small widescreen fixes, ST USA Rev 1, and the test harness. **Not** the 2D
   background widening: it would be written into melonDS's 2D and thrown away with it, so it is built into our own
   2D renderer instead (Phase 8).
7. **Branch names** follow `CLAUDE.md` (`feature/`, `fix/`, `update/`, `docs/`) and never contain the other
   project's name ("ph-pc-recomp", "st-pc-recomp" or similar). Name a branch after what it does.
8. **1.0.0 doesn't wait.** 1.0.0 ships on the current engine when `ENGINE-PLAN.md` Phases 1-5 are done. Each piece
   of this plan ships behind a setting in a normal release; 2.0.0 is the release without melonDS.

## Rules for every phase

- `CLAUDE.md` holds: PC and Android in the same change, both games alike, new sources in the CMake lists and
  `suite/CMakeLists.txt`, menu rows in `engine/tests/menu_manifest.txt` and `MenuRows.java`.
- One branch and one **draft** PR per item, from `main` to `main`. Do not merge anything. Do not stack PRs. If an item
  needs an open PR that hasn't merged, say so in the PR body and base it on `main` anyway, or leave the item for later.
- Credit: every file that takes code, a method or addresses from their work gets a line in `NOTICE.md` (or the game's
  `NOTICE.md`) naming the file, function and commit, in the style already there. Their code is GPL-2.0-or-later and
  can go into this GPL-3.0 program.
- No game code or data in the repo, in tests, or in benchmarks.
- Builds run in CI. Check each PR's checks before calling it done, and report failures as they are.
- Addresses come from `functions.txt` and `hooks.txt` per release, never from a decomp function's name.
- What can't be checked without a game (anything played) is listed as unverified in the PR body and the hand-off.
- From Phase 6 on: a new piece ships off by default, beside melonDS's, with a setting (PC and Android, in the
  manifest) and an automatic fallback. It becomes the default only when the reference comparison (Phase 6) passes
  on both games and its cost per frame and 1% low on PC, the Pixel 8 and the Moto G are no worse than melonDS's.
- The owner reads each phase's hand-off before the next phase starts. Phases 6 to 12 are each started only on the
  owner's go-ahead.

## Where we stand (findings)

**Widescreen.** We already match them on: widened 3D (our vertex squeeze after the clip matrix equals their widened
clip planes), the box test, 2D and capture seeing the centre 256, HD at any resolution, moving HUD sprite clusters,
touch mapped back through moved HUD, PH's camera planes (`ph_hooks.cpp`, azee and azep) and ST's slope table
(`st_hooks.cpp`, bkie, bkip, bkip1). We are ahead on stacked two-screen wide layouts, two-screen 3D shown wide,
cutscene letterbox, pause veil and iris fills, aiming in the margins, and Android parity.

Gaps:

| Gap | Ours | Theirs | Size |
|---|---|---|---|
| PH map tile bounds | not hooked (azee, azep) | `hle_wide.c`, `recomp/hle.txt` (`ov000:0208a404`, `itcm:01ffb7ec`) | S |
| Squeeze only for full-screen viewports | vertex and box squeeze gated by `FFCC_WIDE_ACTIVE` only (CML:59, 61) | `full_viewport()` in `gpu3d.c` | S |
| `ext` captured per polygon list | global `FfccWideExtra` | `g_list_ext` at SWAP_BUFFERS | S to M |
| Clip-matrix read-back in the seam camera | seam camera writes `ClipMatrix`, which the game reads back (CML:85-90) | `gx_read` returns position × projection | S to check |
| 2D background widening | none; sides show only 3D and sprites | `gpu2d.c`: `flat_columns`, `seam_err`, `choose_seams`, `build_slice`, `gpu2d_render_frame` | L |
| Full-width bars cut and filled | bar moves whole | `obj_layout` in `gpu2d.c` | M |
| ST menu bar carried to the edges | none | `st_bar_sides` in `single.c` | S to M |
| ±8 px hysteresis for swinging pieces | sticky moves only | `obj_layout` | S |
| Widescreen in the software renderer | GPU and Compute only | yes | M to L, not planned here |
| Tests | almost none for squeeze, culling, HUD moves, touch unmapping | | |

**ARM9 and runtime.** No correctness gap found. Cross-overlay calls already dispatch at run time
(`analysis.cpp:28-48`, `emit.cpp:174-180`, probes at `emit.cpp:827-901`). A thread re-created on a finished record is
covered by `ntr_nitro_init_context` discarding the old fiber token (`nitro.cpp:84-98`). The fallback is melonDS's
interpreter (`runtime.cpp:900-1024`). Save states hold guest data only, so their link-order pinning doesn't apply.
None of that is tested. Real gaps: no ST USA Rev 1 config (`bkie1`; `game_registry.cpp:20` already asks for it), no
playthrough harness or memory reads in `--input-script`, no switch to force a function onto the interpreter, and
their ARM7 (own interpreter plus compiled blocks) is faster than melonDS's.

**Open PRs** (26, all to `main`, CI green on every head; 12 conflict with `main`). No open PR touches CML, the
recompiler, `gx_*` or ST `hooks.txt`. Ones that touch files this plan touches: #272 (`fiber.cpp`), #255 and #270
(`runtime.cpp`), #262 (`layout.hpp`), #245 (`single_draw.hpp`, `single_screen.hpp`), #233 (`pointer.hpp`), #234
(PH `hooks.txt`, `ph_hooks.cpp`), #275 (`ffcc_stable_uv.inc`), and everything on the menu chain (#231, #266, #267,
#269, #279, #283, #287). Superseded: #229 (by merged #268 plus #274) and the clock part of #232 (by #270).

## Phases

### Phase 0: combined test branch (done, see `handoffs/phase-0.md`)

Goal: one branch with every open PR on top of current `main`, building in CI, so conflicts between them and with
this plan are known.

- Rebuild `test/preview` (PR #278) from `main`. Take every open PR except #229 and #278 itself; take #232 without
  its clock part (#270 has it). Fork PRs (#245, #253, #281, #284) come in through `refs/pull/N/head`.
- Suggested order: #285, #286, #287, #275; #272, #255, #270, #232 (no clock); #274, #245; #262; #234, #233, #236,
  #235; #231, #269, #279, #253, #266, #267, #283; #281, #284. Regenerate `menu_manifest.txt` after each menu PR.
- Update #278's body: what's in, what's out and why, and each conflict with how it was resolved.
- Don't change the source PRs. Where a PR conflicts with `main` on its own, note the fix its owner needs.
- Out: a table per PR (clean / conflict and where / test result), and which PRs this plan's later phases depend on.

### Phase 1: test harness and checks

Goal: the tools the later phases are checked with. Each item its own PR.

- `--input-script`: read memory (u8/u16/u32 at an address, written to the log or a file), wait-until-value, and a
  frame-hash check. Both games; Android through the same script path (say how it is run there).
- A switch to force chosen functions onto the interpreter (their `PH_INTERP=addr,...`), plus a test of the fallback
  on a small hand-written ARM program.
- Whole-function differential test: extend `engine/tests/difftest/difftest.py` from one instruction to sampled
  hand-written functions against Unicorn, and run it in a workflow.
- Playthrough segments: a file format and runner in the style of their `tools/harness` (input, run N frames, read
  memory, picture, save and load state). Ship the runner and two short example segments per game; they stay unrun
  here (no game).
- Scripted checks, written but unrun: ST Save and Quit, and PH leaving Nintendo WFC Setup (the re-created thread).
- Unit tests for what widescreen already does: the squeeze maths, `unmove_hud_x` / `to_ds`, the HUD move rules.
- Write it so Phase 6 can reuse it: the frame-hash check and the playthrough runner take a build to run, so the same
  segment runs on the release build and on the melonDS reference build and the two outputs can be compared.
- The owner's PC has both games, so the scripted checks can be run there, not only written.

### Phase 2: small widescreen fixes

- PH map tile bounds: hook the bounds routine and the unproject call so corner x 0 becomes `-ext` and 255 becomes
  `255 + ext` while the routine runs. azee from their addresses; azep from our `functions.txt`. Say in the PR why ST
  needs none (its rectangle is built once per map load).
- Squeeze only when the viewport is the full screen, for vertices and the box test.
- Capture `ext` when a polygon list starts, so a mid-frame change can't tear a frame.
- Clip-matrix read-back: decide from the code whether the seam camera's written matrix reaches NNS's billboard
  draw (PH `main:02019c14`, also `ov000:020a9eb0` and ov040 `0217d6cc`). If it does, answer reads of 0x04000640 with
  position × projection as the DS has it. Both games.
- The ±8 px hysteresis for swinging HUD pieces (ST's whistle rope).
- No new settings expected. If one appears, it goes on PC and Android.

### Phase 3: benchmarks (done, see `BENCHMARKS.md`)

Replaced by the real-game benchmark on the owner's PC (2026-12-19): ours against their v0.9.9 on the title and four
gameplay scenes, unpaced at 2x and 4x and paced at 60 fps. Answers: their renderer's design is slower than ours
(the 2D on the processor and the read-back); their pieces are worth taking as a starting point (decision 2); their
ARM7 is faster than melonDS's (an earlier finding). Still to measure, inside the later phases: phones, sailing and
busy scenes, and each new piece against melonDS's.

### Phase 4: 2D widening on the melonDS path (dropped)

Moved into our own 2D renderer (Phase 8), so it isn't written twice. The design notes (seam choice, full-width bars,
ST's menu bar, touch in the fills, where it must be off, the setting) carry over to Phase 8 unchanged.

### Phase 5: Spirit Tracks USA Rev 1

- Recognise the dump: header byte 0x1E = 1, SHA-1 `9953bce6…` in `known_roms.cpp`. Repair the `_apfix` dump (47
  bytes in ARM9 main) or name it clearly as unsupported.
- A `bkie1` config: `functions.txt` and `hooks.txt`. Their note (section 2) gives the overlay shifts, the method
  (`tools/rev1/`: match by size and mode, check by relocations) and a table of hook addresses for both revisions.
  Shifts inside an overlay are not constant, so no per-overlay offset.
- Per-release address tables in `st_hooks.hpp`, `st_train.cpp`, `st_zelda.cpp`, `st_prompt.cpp`, `st_warp.cpp`.
- A tool the owner can run on their own dump to produce and verify the config, since no session can. Everything not
  verified against a real dump is listed.

### Phase 6: trim melonDS and build the reference (`ENGINE-PLAN.md` 6.1, 6.2)

- Drop from the build what neither game uses: DSi (`DSi*.cpp`, NAND, camera, NDMA), Wi-Fi, GBA slot, Action Replay,
  the DSi DSP (`teakra`, `DSP_HLE`), homebrew, R4 and SD cartridge types. Measure build size and compile time before
  and after.
- The reference build: a CMake option that keeps melonDS for every piece, built in CI.
- The comparison harness on top of Phase 1's runner: the same segments through the release build and the reference
  build, frames compared at native resolution and sound within a tolerance. It must catch a deliberate one-pixel
  change in a renderer and one in the mixer.
- A seam per piece: one switch per part (hardware, 2D, 3D, ARM7, sound) that picks ours or melonDS's at start-up, so
  each later phase can land behind it.

### Phase 7: the simple hardware (`ENGINE-PLAN.md` 6.3)

- Our own DMA, timers, interrupts, cartridge reads, clock, save chip and SPI (touch screen, firmware settings). Their
  `dmatimer.c`, `io9.c` and `ipc_card.c` as a reference.
- Saves: today's saves load in the new code and the other way round, both games, every region.
- Test: reference comparison identical; save round-trip; the full test matrix.

### Phase 8: our own 2D renderer (`ENGINE-PLAN.md` 6.6)

- Background layers, sprites, rotation and scaling, windows, blending, master brightness, capture; composed on the
  graphics card in OpenGL and GLES, so the HD 3D picture never comes back to the processor. Their `gpu2d.c` as the
  starting point for the DS rules, rewritten as shaders or tiled passes.
- Widescreen built in from the start: the background 9-slice (Phase 4's design), full-width bars, ST's menu bar,
  touch in the fills, the ±8 px hysteresis; with the seam analysis as plain C++ with unit tests.
- Keep what we have today on top: HD text, the cinema bars, the pause veil and iris fills, two-screen layouts, the
  filters (Smooth, xBR, HQx), 60 fps interpolation.
- Their visual extras as settings, off by default: smooth 2D (rounded redraw of the HUD and menus) and the
  RocknRoll One text font (SIL Open Font License, credited).
- Test: every screen of both games identical to the reference at native resolution; the wide modes; cost per frame
  and 1% low on PC, the Pixel 8 and the Moto G.

### Phase 9: our own 3D renderer (`ENGINE-PLAN.md` 6.7)

- Built on the runtime's geometry hooks (`gx_hook`, `gx_stream`): our own geometry engine and rasteriser in OpenGL
  and GLES, replacing `GPU3D` and melonDS's texture cache. Their `gpu3d.c` and `gl3d.c` as the starting point.
- Keep: HD at any scale, the widescreen squeeze, the seam camera, 60 fps interpolation, the texture filters, save
  states.
- Their visual extras as settings, off by default: sun shadows, glow, 3D item icons, the HD texture filters.
- Test: 3D scenes identical to the reference at 1x, then checked by eye at higher scales; cost per frame and 1% low
  on PC, the Pixel 8 and the Moto G, unpaced and at 60 fps, against today's renderer.

### Phase 10: the ARM7, recompiled (`ENGINE-PLAN.md` 6.4)

- Run the ARM7 binary (it is in every ROM) through our recompiler, as the ARM9 already is, with an interpreter as the
  fallback. Their `arm7.c` (interpreter plus compiled blocks) as a reference; the goal is past it, fully recompiled.
- Or, where simpler, handle the ARM9's commands to the ARM7 directly (high-level), piece by piece.
- Test: sound, touch, microphone (every blow in PH), clock, both games and every region, against the reference.

### Phase 11: sound (`ENGINE-PLAN.md` 6.5)

- Our own mixer driven by the sound commands, replacing melonDS's SPU. Their `spu.c` as a reference.
- Test: sound against the reference within tolerance; latency on the Pixel 8.

### Phase 12: melonDS out of the release builds (`ENGINE-PLAN.md` 6.8)

- Release builds stop linking melonDS; the reference build keeps it and still runs in CI.
- Test: the full matrix; release size. Released as 2.0.0.

## Not in this plan

Items from their notes that we lack and that are worth a later look: ST music and sound-effect volume sliders and
text speed, PH walking through the speed and angle getters, the pause byte, Cyclone Slate symbols by button, the
sea Stop/Go brake, lag-frame skipping in two-screen 3D, the 7 to 8 frame pen-up gap, ST's DS Protect MAC and save
flash details, the ST shop button trap. Their question to us is also open: a reliable way to start a sword clash.

## How a phase ends

1. Everything committed and pushed; one draft PR per item, checks looked at.
2. A hand-off file `docs/wide-arm9/handoffs/phase-N.md`: what was done (PR numbers), what failed or was skipped and
   why, what is unverified, decisions the owner still owes, and exact first steps for the next phase.
3. The hand-off and any change to this plan go on the plan branch (the branch this file is on), not into item PRs.
4. A new session is started for the next phase from the plan branch, told to read this file and the hand-off.
   From Phase 6 on, each phase waits for the owner's go-ahead.

Order: Phase 1, then Phases 2 and 5 (either order, both small), then 6 to 12 in order. Phase 10 may run alongside
Phases 8 and 9, since it touches different files.
