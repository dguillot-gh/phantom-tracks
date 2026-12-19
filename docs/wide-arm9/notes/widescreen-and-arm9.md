# Widescreen and the recompiled ARM9: how PH-PC-Recomp and ST-PC-Recomp do it

A technical hand-off for the phantom-tracks team. It covers both our ports:
[PH-PC-Recomp](https://github.com/LinkFarore/PH-PC-Recomp) (Phantom Hourglass) and
[ST-PC-Recomp](https://github.com/LinkFarore/ST-PC-Recomp) (Spirit Tracks). They share one runtime and one recompiler, so
most of this applies to both, and the game-specific parts are marked **PH** or **ST**.

- **Addresses:** PH is USA (AZEE) Rev 0. ST is USA Rev 0, with Rev 1 in brackets where it differs.
- **Code:** both repos are GPL-2.0-or-later, so it can go into your GPL-3.0 project. A line of credit in the files you
  port is appreciated, as you did for `texfilter.c`.
- **Source:** the file names below are in our public repos. The longer write-ups are PH's `docs/TECHNICAL.md` and ST's
  `docs/RUNTIME.md`.
- **Nothing ROM-derived:** this note contains no game code. The C example in part 2 is hand-written to show the shape
  of the output.

---

## Part 1: Widescreen

The rule we followed: **leave the game's camera alone and stop throwing away what's beside the DS picture.** The centre
256 columns stay exactly the DS picture, and the sides show real geometry the game already sent. That needs five things:
the 3D engine, the 2D engines, touch mapping back, the game's own culling, and (PH) the map's tile bounds.

The width is set as extra columns per side, `ext`: 16:9 at 192 lines is `ext` = 43 (256 + 2 x 43 = 342). The 3D
buffers allow up to 448 columns (21:9).

### 1. 3D: widen the clip planes and the box test (`runtime/src/gpu3d.c`, our own renderer)
- **Clipping:** the x planes are widened instead of the projection. A polygon's clip-space x is tested against
  `±w x (256 + 2·ext) / 256` rather than `±w`. The viewport's x origin is shifted by `ext`, so the DS's 256 columns land
  in the middle of a 256 + 2·ext buffer.
- **Box test** (GXFIFO 0x70, the game's own visibility test): the x side of the test uses the same widened `w`.
  Otherwise the game drops whole models whose box lies only in the extension.
- **Only full-screen viewports.** Widening applies only when the viewport is the whole screen (`0xBFFF0000`). Small
  viewports (UI models, item close-ups) are left as the DS has them.
- **`ext` is per polygon list.** It is captured when each list starts (`SWAP_BUFFERS`), because the setting can change
  mid-frame.
- **What the 2D engines see:** the 3D layer and display capture get the centre 256 columns (`g_3d_line`). The full
  width (`g_3d_wide`) goes only to the final picture. Display capture therefore still records exactly what the DS
  would.
- **Skipped scenes:** scenes that put 3D on both screens through display capture stay 4:3.
- **On the graphics card** (`gl3d.c`): the HD renderer uses the same widened clip and offset at any internal
  resolution.
- **Trap: the game reads the clip matrix back.** NNS's billboard draw (PH `main:02019c14`) reads 0x04000640 (the clip
  matrix) and loads it as the projection. Widening the clip test keeps that matrix the DS's own. If you instead bake a
  wider projection or a zoom into the matrix, answer those reads with position × projection as the DS computes it, or
  billboards get the change twice. In PH, `ov000:020a9eb0` and ov040 `0217d6cc` read it too.

### 2. 2D: render both engines wide (`runtime/src/gpu2d.c`, `obj_layout`)
- **Backgrounds, 9-slice:** each background is cut at a seam near each edge, and the strip next to the seam is
  repeated outward.
  - The seam is chosen per screen by looking for a strip that tiles cleanly with an 8, 16 or 32 px period.
  - Painted art that doesn't tile gets a per-row fill with the backdrop colour.
  - The analysis runs on the DS-width picture recovered from the previous wide frame, so there is no second render.
  - Cost: about 1.5x the 2D time of normal width (4.5 ms against 2.8 ms for both screens on our build machine).
- **Sprites in clusters:**
  - Small clusters against the left or right edge (hearts, Rupees, the Menu and item buttons) move out to the new
    edges.
  - Dialogue boxes, centred menus and tall side panels stay centred.
  - A panel that the DS cuts at its edge stays anchored to that edge.
- **Swinging pieces** (ST: the train whistle's rope) flipped between left and right anchors every few frames. The fix is
  hysteresis: a group that overlaps last frame's group (±8 px) keeps last frame's anchor while it stays near the
  threshold.
- **Full-width bars** (the Menu and item bars):
  - Cut once, at the column nearest the middle that no piece straddles. The left part slides left and the right part
    slides right.
  - The gap is filled row by row with copies of each piece that repeats across 40% or more of the bar, at that piece's
    own spacing.
  - Moving pieces one by one tore the bars apart, and filling with "whatever repeats in this row" stamped digits and
    bottles into the gap.
  - When the two halves have different palettes (PH's early sea bar, green and blue panels), a cut between panels is
    preferred, and the left panel's end cap moves with the right panel.
- **ST's menu bar is a background,** with rounded corners at the DS screen's edges. Each row is carried on to the
  window's edges from its outer run of pixels (`st_bar_sides`), only while the bar isn't sliding.

### 3. Touches mapped back
A tap on a moved HUD piece is sent to where the game drew it. A tap in a side fill is clamped to the DS column the fill
was copied from. Every port-made tap (cannon shots, button prompts) goes through the same mapping.

### 4. The game's own culling: the camera's side planes
Both games cull actors (people, grass, signs, enemies) against four camera planes built from the DS's 4:3 view, so
things popped in at the sides of the wide picture even with the clip planes widened. The two games build their planes
differently.

- **PH: wrap the rebuild.**
  - The test: `ov000:0207a168` takes the actor's sphere (actor +0xA4) and calls `02088014`, which tests it against four
    planes at camera +0x10C, `{nx, ny, nz, d}` x4 in camera space (top, bottom, then the two sides; `d` is 0).
  - The camera rebuilds the planes every frame in `ov000:02087070` (its vtable +0x20, called from `0208dea4` right
    after the update), so poking them does nothing. We wrap that function (`hle_camera_planes`, `assist.c`).
  - After the original runs, we turn the two side planes out: `t = -nz / |nx| x (256 + 2·ext) / 256`, then
    renormalise.
  - Sanity check: a plane must have `ny == 0`, `nz < 0` and `nx != 0`, or it's left alone.
  - Check: an actor at DS x -58 in Mercay was hidden before and drawn after. `PH_NOWIDECULL=1` turns it off.
- **ST: set the slope the function reads.**
  - `func_ov000_020764c0` (Rev 0 `020764a0`, Rev 1 `020764d4`) builds the planes from the field of view. The side pair
    is the top/bottom slope divided by `k`, a 4.12 value (0xC00 = 3/4 = 192/256) that it writes once into a table, with
    its square, each behind a "done" bit.
  - Literal pool: +0x1C8 is the guard words (bits at +8 and +0xC), and +0x1CC is the table (Rev 0 `020b2430`, Rev 1
    `020b2470`).
  - Every frame, before the camera runs, we write `k = 192 / (256 + 2·ext)` (4.12) and its square, and set both bits
    (`st_camera_planes`, `assist_st.c`). No hook is needed.
  - We first check the function's first three words (`E92D4FF8 E1A04000 E59410AC`) to know ov000 is loaded.
  - The function doesn't run in the opening (`demo_train`), where the table stays 0.
  - Credit where it's due: you found this one first. We checked it against the code.
- **Side effect (both games):** drawing more actors changes frame timing slightly, so scripted runs with and without it
  drift apart after a while.

### 5. PH only: the map's tile bounds
PH's overworld map draws only the tiles inside a rectangle found by unprojecting the screen corners (x = 0 and 255) onto
the ground: `ov000:0208a404`, which calls `itcm:01ffb7ec` for each corner. We wrap both (`hle_wide.c`). While the bounds
routine runs, corner x 0 becomes `-ext` and 255 becomes `255 + ext`.

ST's equivalent rectangle (`ov000:0207fd9c`) runs only once per map load, and we haven't needed a hook there.

### Things to know
- **Keep the centre identical.** If the centre 256 columns are pixel-identical to a non-wide run, comparing DS and port
  pictures stays trivial.
- **Turn widescreen off for dual-screen 3D scenes** that rely on capture, and for any scene where a game element sits
  at the DS edge by design.

---

## Part 2: The recompiled ARM9 ("custom ARM9")

Neither port emulates the ARM9. The game's code is **statically recompiled to C at build time** from the player's own
ROM, using the zeldaret decomps' symbol and relocation data, and linked with a native runtime that stands in for the DS
hardware. The ARM7 is different: it runs on our own interpreter, plus compiled blocks in ST.

### The recompiler (`recomp/`, Python)
- **`db.py`** loads the modules (main, ITCM, the overlays), the function list, symbols and relocations from a zeldaret
  checkout.
  - It reads `extract/<ver>/header.yaml` for the game code and revision.
  - It picks `config/usa1` when present (ST Rev 1, from our `tools/rev1`), otherwise `usa`.
- **`translate.py`** turns one function at a time into C, from an ARMv5TE/Thumb decoder.
  - Each guest function becomes `void f_<module>_<addr>(Cpu *c)`.
  - Registers live in `c->r[]` and the flags in `c->n/z/c/v/q`, each 0 or 1.
  - Branches inside a function become `goto`s, `BL`/`BLX` become C calls, and returns become `return`.
  - Switch tables are recognised.
  - A computed jump checks the return address first, then the function's own targets, then continues wherever LR
    points.
- **`recomp.py`** writes `gen/*.c` (400 functions per file, so they compile in parallel) and a function table: address,
  module, the function's first bytes, and an overlay fingerprint.
  - It records the game code and header version, and the program refuses any other ROM.
- **Hooks** live in `recomp/hle.txt` (PH), `hle_st.txt` (ST Rev 0) and `hle_st_usa1.txt` (ST Rev 1), one line each:
  `module:address replace|wrap c_function`.
  - `replace` makes the guest function a call to native code.
  - `wrap` keeps the translation as `f_<module>_<addr>_orig` (also callable as `<c_function>_orig`) and runs the native
    function instead. That function usually calls the original and adjusts the inputs or outputs (the camera-plane hook
    above is one).

What the output looks like (hand-written, not game code):

```c
void f_main_02001234(Cpu *c) {            /* push {r4, lr}; ... */
    u32 sp = c->r[13] - 8; wr32(sp, c->r[4]); wr32(sp + 4, c->r[14]); c->r[13] = sp;
    c->r[4] = c->r[0];
    c->r[14] = 0x02001240u; f_main_02005678(c);       /* bl: a direct C call */
    if (c->r[0] == 0) goto L_0200124c;                 /* cmp r0, #0; beq */
    ...
L_0200124c:
    c->r[4] = rd32(c->r[13]); c->r[13] += 8; return; /* pop {r4, pc} */
}
```

### Overlays and dispatch (`runtime/src/dispatch.c`)
- **The lookup:** overlays share addresses, so an address can name several functions. The dispatcher hashes the address
  and picks the candidate whose original bytes match what's currently in RAM: the function's signature first, then a
  whole-overlay fingerprint.
- **Trap: relocations can name the wrong overlay of a shared slot.**
  - We saw a decomp relocation point at ov002 while the code really called ov006 at the same address. ST's map view then
    couldn't be closed.
  - The fix (`translate.py resolve()`): a direct call into an overlay becomes a run-time dispatch whenever another
    overlay starts a function at the same address. In PH, 7 call sites dispatch for this reason.
- **Trap: a decomp's function names are not the USA addresses.**
  - PH: the decomp's `func_ov00_020b0b0c` runs at USA `020b0aac`.
  - ST: names were Rev 0 addresses, and Rev 1 shifts differ per overlay and even inside one.
  - Take addresses from the config, never from names.

### The runtime (`runtime/`, C)
- **CPU state:** `Cpu` (`include/arm.h`) holds `r[16]`, flags, cpsr/spsr, and the banked r13/r14/spsr per mode.
- **Memory** (`mem9.c`, `io9.c`): `rd8/16/32` and `wr8/16/32` serve main RAM, the TCMs, palettes, VRAM (with bank
  mapping), OAM, I/O, the divider/sqrt unit and IRQ registers.
- **BIOS calls and CP15** (`hle9.c`): SWIs are done natively. The player's BIOS file is still needed for the ARM7 and
  for DS Protect.
- **Threads** (`threads.c`):
  - Recompiled code keeps guest call frames on the host stack, so every guest thread gets its own host stack. A context
    load (`OS_LoadContext`, or the IRQ return rewriting the stack) becomes a coroutine switch keyed by the guest
    OSThread address.
  - Switching uses `__builtin_setjmp` / `__builtin_longjmp` plus a few instructions to start a thread on its own stack.
    The compiler spills every live register, so a parked thread lives entirely in its stack memory. That is what makes
    save states possible.
  - On Windows the TEB's stack range is switched as well, as fibers do.
  - It's x86-64 only today (two small asm spots). ARM64 for Android would need those two rewritten.
- **Trap: a thread re-created on an ended thread's record.**
  - Wrap `OS_CreateThread` (PH `main:0200d5e4`, ST `main:02026ba4`, both Thumb) and drop any parked coroutine still
    keyed to that record.
  - Otherwise the old one resumes with a start address of 0. That was ST's Save and Quit hang and PH's stuck exit from
    Nintendo WFC Setup.
- **Timing** (`sched.c`):
  - Emulated time moves when the ARM9 waits (halt, `IntrWait`), polls hardware, or spins in a loop.
  - Scanlines, VBlank, timers, DMA and the ARM7's time slices run from the scheduler.
  - IRQs are taken at those points.
- **Fallback for code the scan missed** (`interp9.c` on `armcore.c`):
  - A call or jump to an address with no recompiled function (a computed jump into the middle of a function, code
    built at run time) runs on our ARM946 interpreter until it returns to the caller.
  - When the interpreted code reaches a recompiled function's start, that function runs natively and the interpreter
    carries on at the return address.
  - SWIs go to the runtime, and time moves every 50,000 instructions so wait loops see their interrupts.
  - Each address is logged once. `PH_INTERP=addr,...` forces chosen functions onto the interpreter to test it.
- **DS Protect** (ST) runs faithfully through the recompiled code. Our notes list the functions it checks.

### Our own ARM interpreter (`armcore.c`, `include/armcore_impl.h`)
- **What it is:** written from GBATEK and the ARM ARM (no emulator's code) to replace Unicorn, which was GPL-2.0-only.
- **Interface:** it runs on the same `Cpu` record, with memory through six bus functions and hooks for SWI,
  coprocessor, PSR writes, undefined instructions and jumps.
- **Two rule sets:** `v5` picks the ARM946's rules (ARM9 fallback) or the ARM7TDMI's: loads into PC switching state,
  misaligned halfword loads, LDM/STM with the base in the list, empty lists, and the DSP instructions.
- **Trap: count a Thumb BL pair as one step,** as QEMU and Unicorn do, or every slice after the first BL ends one
  instruction off.
- **How it was proven:** `PH_A7LOG=FILE` writes the ARM7's instruction count, registers and a RAM checksum after every
  slice.
  - Harness runs are deterministic, so the two cores had to give byte-identical files.
  - They did over 26.6 million slices, and ours ran 8–21% faster.

### The ARM7: interpreter plus compiled blocks (ST; PH uses the interpreter alone for now)
- **What a block is:** a stretch from a jump target to the next instruction that may jump, at most 48 instructions.
- **How it's compiled:** each instruction calls the interpreter's own code with the instruction word as a constant, so
  the C compiler folds the decoding away.
- **When a block runs:** only where one starts at the PC, it fits in what's left of the slice, and its bytes still match
  memory (checked on first use, after any write over its bytes, and after a state load). Everything else (the BIOS,
  unreached code) runs on the interpreter.
- **Proof it's exact:** instruction counts per slice are unchanged, so `PH_A7LOG` is identical with and without blocks.
- **Which code becomes blocks:** from test runs (`PH_A7PROF` → `tools/arm7prof.py` → `recomp/arm7_bki.txt`, addresses
  and lengths only).
- **Result** (Aboda): 89% of ARM7 instructions in blocks, 153 M/s against 88 M/s.

### Save states across builds (why the link order matters)
- **What a state is:** copied memory plus each thread's stack, so the return addresses on those stacks must stay put.
  The core (game code plus runtime core) links first, between two markers (`runtime/link_order.mk`). The button layer,
  menus and window link after it and may change between builds.
- **Pinning:** `tools/pin_layout.py` pads so that the core's constants, data and bss stay at fixed addresses from build
  to build.
- **Traps:**
  - GCC's `.text.cold` / `.text.startup` ignore link order, so use `-fno-reorder-functions
    -fno-reorder-blocks-and-partition`.
  - On Linux, mergeable string and float constants and `.data.rel.ro` let the movable part move the core's constants, so
    compile it with `-fno-merge-constants -fno-pie`.
  - A new libc import grows the import table and moves the data.
  - Turn the stack protector off: its canary differs per run.
- **On Windows:** MinGW has no native TLS, and `__thread` in per-pixel code became a call per pixel (5x slower at sea).
  Pass the state as a struct instead.

### Testing it
- **`tests/difftest.py`:** a differential test of the recompiled C against Unicorn's ARM946 (a developer tool only).
  Each sampled function runs from the same random, pointer-rich memory and registers on both, and every register,
  flag and byte of memory is compared afterwards. `tracecmp.py` finds the first instruction where they part.
- **A scripted harness** (`tools/harness/`) drives the program over stdin/stdout: input, run N frames, read memory,
  take pictures, save and load states. Our nightly playthroughs (25 segments for PH, 19 for ST) run natively and under
  Wine.

---

Questions are welcome any time on PH-PC-Recomp or ST-PC-Recomp (issues or discussions).

— PH-PC-Recomp / ST-PC-Recomp
