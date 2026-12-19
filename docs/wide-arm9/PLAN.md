# Widescreen, test harness and renderer plan

A phased plan for bringing over what LinkFarore's PH-PC-Recomp and ST-PC-Recomp teams sent us (widescreen methods
and recompiled-ARM9 lessons), measuring their renderer and CPU cores against ours, and sorting out the open pull
requests on the way. Written 2026-12-19 against `main` at `bdc0bbb`.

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

1. **End goal: a custom renderer.** If the numbers support it, their renderer (`gpu3d`/`gpu2d`/`gl3d`) is ported in
   as a selectable renderer beside melonDS on PC and Android, brought to feature parity, then made the default. Not
   started until the Phase 3 report is read and approved.
2. **ARM9 / ARM7:** measure first. No port of their CPU code until the Phase 3 report is read and approved.
3. **Benchmarks are synthetic for now.** The sessions run in the cloud with no game files. Nobody asks for a ROM, and
   no game data is committed. Real-game numbers come later from the owner's PC.
4. **Phones first, PC second** when judging whether a change is worth it. Their code is x86-64 and desktop OpenGL
   today, so the cost of ARM64 and GLES counts.
5. **Open PRs:** rebuild the combined test branch (#278, `test/preview`) with every open PR except the superseded
   ones. It is a test bed only. New work still branches from `main` and targets `main`, one draft PR per item.
6. **Fix now on the melonDS path, without waiting for the renderer decision:** the small widescreen fixes, 2D
   background widening, ST USA Rev 1, and the test harness.
7. **Branch names** follow `CLAUDE.md` (`feature/`, `fix/`, `update/`, `docs/`) and never contain the other
   project's name ("ph-pc-recomp", "st-pc-recomp" or similar). Name a branch after what it does.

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

### Phase 0: combined test branch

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

### Phase 3: synthetic benchmarks and the report

Goal: a written answer to "is their renderer, ARM9 approach or ARM7 worth porting", with numbers, for the owner to
decide on.

- 3D: hand-made GX command lists (low, typical and heavy polygon counts; textured, translucent, edge-marked) replayed
  through melonDS's software renderer, our GL and Compute paths where a context is available, and their `gpu3d.c`
  and `gl3d.c`. Same output size, 1x and 4x.
- 2D: hand-made scenes (4 backgrounds, 128 sprites, windows, blending) through melonDS's 2D and their `gpu2d.c`, at
  256 and at wide widths (their 9-slice costs 1.5x by their own figure).
- CPU: a hand-written ARM test program (integer loops, memory, calls, Thumb) through our recompiler (TinyCC and
  clang builds), their recompiler output, melonDS's interpreter and their interpreter. ARM7: melonDS's interpreter
  against their interpreter and compiled blocks.
- Report x86-64 numbers from CI or the container, and state plainly what they can't show: software GL in a
  container says nothing about a phone's GPU. Add an ARM64 build of the benchmark (one binary or a debug screen) that
  the owner can run on a phone later, and a one-command PC script for real-game numbers later.
- Also compare by reading: what each renderer does that the other can't (accuracy, widescreen in software, hooks for
  60 fps interpolation, HD text, the seam camera, texture filters, save states), and what porting theirs to ARM64
  and GLES would take.
- Out: `docs/wide-arm9/BENCHMARKS.md` with method, numbers, limits and a recommendation for each of the three
  questions. The owner decides on Phases 6 and 7 from this report; Phases 4 and 5 don't wait for it.

### Phase 4: 2D widening on the melonDS path

- Background 9-slice: seam choice per screen from a strip that tiles at 8, 16 or 32 px, repeated outward; per-row
  backdrop fill for painted art; analysis on the previous frame's DS-width picture.
- Write the seam analysis as plain C++ in the engine with unit tests, separate from the drawing, so a later renderer
  reuses it. Draw it in the GL and Compute paths; measure the cost on both.
- Full-width bars: one cut at the column nearest the middle that no piece straddles, gap filled row by row with
  pieces that repeat across 40% or more of the bar; the palette rule for PH's early sea bar.
- ST's menu bar (a background) carried to the window's edges while it isn't sliding.
- Touch: a tap in a side fill clamps to the DS column the fill was copied from; port-made taps use the same mapping.
- Off where it must be: two-screen 3D scenes through capture, and scenes with an element at the DS edge by design.
- A setting to turn the fills off, on PC and Android, both games, in the manifest.

### Phase 5: Spirit Tracks USA Rev 1

- Recognise the dump: header byte 0x1E = 1, SHA-1 `9953bce6…` in `known_roms.cpp`. Repair the `_apfix` dump (47
  bytes in ARM9 main) or name it clearly as unsupported.
- A `bkie1` config: `functions.txt` and `hooks.txt`. Their note (section 2) gives the overlay shifts, the method
  (`tools/rev1/`: match by size and mode, check by relocations) and a table of hook addresses for both revisions.
  Shifts inside an overlay are not constant, so no per-overlay offset.
- Per-release address tables in `st_hooks.hpp`, `st_train.cpp`, `st_zelda.cpp`, `st_prompt.cpp`, `st_warp.cpp`.
- A tool the owner can run on their own dump to produce and verify the config, since no session can. Everything not
  verified against a real dump is listed.

### Phase 6 (needs approval after Phase 3): their renderer beside melonDS

Outline only; the Phase 3 report replaces this with a real plan. Bring `gpu3d`/`gpu2d`/`gl3d` in as a third
renderer choice with the fallback chain kept, ARM64 and GLES first, then parity item by item (60 fps interpolation,
HD text, seam camera, filters, cinema bars, save states), on PC and Android, both games, then default.

### Phase 7 (needs approval after Phase 3): CPU cores

Outline only. Candidates in order of likely value: compiled ARM7 blocks at `runtime.cpp:340`
(`ENGINE-PLAN.md` Phase 6.4), then anything the benchmark shows in the ARM9 path.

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
   Phases 6 and 7 are not started without the owner's go-ahead: after Phase 5, stop.
