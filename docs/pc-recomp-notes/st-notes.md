# Spirit Tracks: technical hand-off from ST-PC-Recomp to Phantom Tracks

Hi! I make the ST-PC-Recomp and PH-PC-Recomp ports. Phantom Tracks is a great project, and thank you for the credit in
your CREDITS and NOTICE files. We've been reading each other's work, so this is our side of the sharing: everything we
know about the items below, written so it can be handed to an AI assistant or a person as reference material.

## How to read this

- **Source.** Every fact comes from our own runs of *The Legend of Zelda: Spirit Tracks* (USA), checked by reading memory
  while the game runs, by forcing inputs, or by taking pictures. Each fact is marked:
  - **confirmed**: measured or tested in play;
  - **observed**: seen many times but not traced through the code;
  - **inferred**: our reading, not checked.

  Please check anything you build on in your own runs. This is another project's notes, not a spec.
- **Addresses.** USA **Rev 0** (zeldaret/st's `usa` target) unless a line says Rev 1. "Rev 0 = Rev 1" means the address is
  the same in both. main, ITCM and DTCM never move between revisions; overlays do (section 2).
- **Decomp names carry the EUR address.** `func_ov026_02102924` is at 02102904 in USA Rev 0, 02102a24 in Rev 1 and
  02102924 in EUR. Always look a name up in the config's `symbols.txt`; never read the number in the name as a USA
  address.
- **Formats.**
  - Positions and matrices are fx32 (4.12 fixed point: 4096 = 1.0).
  - Angles are u16 (0x10000 = a full turn; 0 = +z, 0x4000 = +x).
  - Touch-screen coordinates are DS pixels (256 x 192).
  - FourCC IDs are written here as text (`DOPA`); the map files store them byte-reversed.
- **How our code hooks the game.** ST-PC-Recomp is a static recompilation: each game function becomes a C function. A
  hook is listed in `recomp/hle_st.txt` (Rev 0) or `recomp/hle_st_usa1.txt` (Rev 1), and is one of two kinds:
  - `wrap`: our C runs and calls the original as `<name>_orig`, so code can go before or after it and arguments can be
    changed;
  - `replace`: our C runs instead of the original.

  In an emulator-hosted port, a `wrap` corresponds to a hook at the function's entry, plus one at its return where we
  act after the original. We read and write game memory directly at DS addresses (`rd32` / `wr32` in our code).
- **Licences.** Our code is GPL-2.0-or-later, which can go into a GPL-3.0 project, so you may take code as well as facts.
  Please keep the copyright notices and say where it came from. Repo: `github.com/LinkFarore/ST-PC-Recomp`. File paths
  below are inside it.

## 1. What we used from you (thank you!)

These are facts, not code: your code is GPL-3.0 and ours is GPL-2.0-or-later. We checked each fact in our own runs on
Rev 0 and Rev 1, then wrote our own code.

- **Widescreen culling:** the camera's view-plane function (ov000 `020764a0`, Rev 1 `020764d4`), with its 3/4 table and
  two "done" bits from the literal pool (+0x1C8 / +0x1CC). In our build, things at the edges of a 16:9 picture stopped
  popping in. Our version: `st_camera_planes()` in `runtime/src/assist_st.c` (section 5.8).
- **Train speed:** the `TrainSpeedPreset` table behind ov026 `02102904` (Rev 1 `02102a24`). We scale the Default preset
  for an optional train-speed setting (`st_train_speed()`, section 4.8).
- **Inventory counts:** the item manager's arrows / bombs / potions at +0x1A / +0x1B / +0x1C. We checked bombs: 19 -> 18
  after one throw.
- **Your notes on the text engine and the flute / duet hooks.** They saved us a lot of digging.

---

## 2. USA Rev 1 support

Your README says Rev 1 isn't supported yet. We have shipped a Rev 1 program since our v0.9.0. It passes our whole
19-segment test playthrough, except one harness setup (a Warp Phantom vanishes in smoke when struck; not solved).

### 2.1 Telling the revisions apart (confirmed)

| | Rev 0 | Rev 1 |
|---|---|---|
| Header | `SPIRITTRACKS` / `BKIE`, byte 0x1E = 0 | same, byte 0x1E = 1 |
| SHA-1 | `1f0921b5…` (zeldaret/st's `st_usa.sha1`) | `9953bce6ce32c35d084300c32b555b40aa013047` |
| Size | 128 MiB | 128 MiB |

Most people's USA dump is Rev 1, and a Rev 1 dump fails zeldaret/st's `usa` build checks.

An "_apfix" dump (anti-piracy patched, common online) is Rev 0 with 47 bytes changed in ARM9 main: the `bx lr` at
020009F8 becomes a branch to 02000200, and there are 0x2C bytes of patch code at 02000200. Restoring those two places
gives the clean SHA-1, and nothing else in the game reaches them.

### 2.2 What changed between Rev 0 and Rev 1 (confirmed)

- main, ITCM and DTCM have the same size, layout and code.
- ov000 grew by 0x40 bytes, so every overlay loaded after it moved. Base shifts from Rev 0 to Rev 1:

  | Overlays | Shift |
  |---|---|
  | ov001-025 | +0x40 |
  | ov026-031 | +0x120 |
  | ov032-052 | +0x140 |
  | ov053-070 | +0x120 |
  | ov071-094 | +0x180 |
  | ov095-096 | +0x1E0 |
  | ov097-113 | +0x200 |
- Code size changed in ov000, 004, 009, 018, 024, 031, 032, 037, 041, 044, 049, 057, 063, 068, 070, 073, 075, 080, 094,
  095, 097 and 100. ov080 has the most changes (about 30 functions resized). Data and BSS sizes are unchanged everywhere.
- **Shifts inside an overlay are not constant.** ov000 moves +0x34 at 02070fe0 but +0x54 at 02096ad4. So you cannot turn
  a Rev 0 address into a Rev 1 one by adding a per-overlay offset. Convert each address through the function's name in a
  Rev 1 config, or use the table in 2.4.

### 2.3 How we build a Rev 1 config

The scripts are in `tools/rev1/`: plain Python, using only zeldaret/st's config and `dsd` output.

1. **Extract.** Run `dsd rom extract` and `dsd init` (ds-decomp v0.12.0, the tool zeldaret/st uses) on the Rev 1 ROM.
   This gives Rev 1 function bounds and relocations, with no names.
2. **Match functions** (`symmap.py`). For each module, line up the Rev 0 function list (from zeldaret's config) with the
   Rev 1 list as sequences of (size, ARM/Thumb), using `difflib.SequenceMatcher`.
   - Equal runs are "exact" matches; same-length replaced runs with the same mode are "resized" matches.
   - 32,415 of 32,505 functions match exactly, 78 were resized by Nintendo's patch and 12 have no counterpart.
   - Some unmatched lines in main are just `dsd init` splitting the same code differently (e.g. `__dorounddecup`: 0x50
     in one, 0x4C + 0x4 in the other).
   - The list is in `rev1_changed_functions.txt`. Those 78 functions are where a human needs to look.
3. **Check the map** (`mapcheck.py`). Re-target every Rev 0 call relocation inside an exactly matched function through the
   map, and decode the branch from the Rev 1 bytes. 94,811 of 94,830 reach the mapped target.
4. **Write the config** (`build_config.py`) to `config/usa1/arm9`. It contains:
   - dsd's function bounds, with the decomp's names wherever they match;
   - the decomp's relocations translated at both ends, wherever the source lies in an exactly matched function or in
     data;
   - dsd's own relocations for the functions Rev 1 changed;
   - no relocations that dsd found but the decomp had dropped (data the decomp knows isn't a pointer).
5. **Verify** (`verify_calls.py`). Every call relocation in the final config is checked against the encoded branch.
   95,788 of 95,806 match; the 18 others are inside changed code in ov068, ov075 and ov080.

Two tooling traps we hit:

- **DS Protect symbols.** Symbol lines with `dsprot=(size,key)` contain nested parentheses, so a regex like
  `kind:(\w+)(\(([^)]*)\))?` silently drops those 16 functions.
- **Shared overlay slots.** A relocation can name the wrong overlay of a slot that several overlays share. ov024's call at
  0x020C8520 goes to ov006 (the map UI), but its reloc says ov002. With the wrong target, the map view could never be
  closed. Treat cross-overlay targets in shared slots as a run-time choice: check which overlay is loaded.

Also: relocations with `add:0x1400` (DS Protect's hidden pointers, where the literal is target + 0x1400) have an extra
field between `to:` and `module:`.

### 2.4 Every hook address in this document, both revisions

| What | Rev 0 | Rev 1 |
|---|---|---|
| OS_SaveContext / OS_LoadContext | main 020270f8 / 02027144 | same |
| OS_CreateThread | main 02026ba4 | same |
| Scene-change request / loader (ov001, Thumb) | 020b6904 / 020b6738 | 020b6944 / 020b6778 |
| Adventure update, once a frame in play (ov017) | 020bb640 | 020bb680 |
| Link's no-stylus control (ov000) | 02096ad4 (called from 020be554) | 02096b28 (from 020be594) |
| NNSi_SndPlayerStartSeq / SND_SetPlayerVolume / NNS_SndStrmSetVolume | main 020032c8 / 0202a34c / 020067b4 | same |
| BMG INF1 entry lookup (ov000) | 02067548 | same |
| Message window character step (ov000) | 020686b8 | same |
| Phantom Zelda walk step (ov093) | 0216b040 | 0216b1c0 |
| Phantom Zelda path line / end marker (ov093) | 0216b5ec / 021691c0 | 0216b76c / 02169340 |
| NNS_G2dCharCanvasDrawChar | main 02008a0c | same |
| Camera view planes (ov000) | 020764a0 | 020764d4 |
| Train speed preset getter (ov026) | 02102904 | 02102a24 |
| Train speed preset table | 02135fcc | 021360ec |
| Crested Door set-state (ov033) | 0211a9ec | 0211ab2c |
| Door warp handler (ov000) | 02070fe0 | 02071014 |
| ActorCharacter_12C vtable (people) | 021131e4 | 02113324 |
| gSaveManager | 020b6288 | 020b62d0 |
| DS Protect version variable | 020c4620 | 020c4660 |

---

## 3. Shared basics the gimmicks are built on

### 3.1 Where game state lives

Rev 0 addresses; main RAM and DTCM are the same in Rev 1 unless noted.

| What | Where | Status |
|---|---|---|
| Touch-screen UI mode | `*(*0x0204A068)` (see the list below) | confirmed |
| Back to the field UI | `UnkStruct_0204a088::func_ov000_020611fc` (Rev 0 020611DC), as ov006 020B68BC calls it | confirmed |
| Pause screen up | `*0x0204A274 == 1 && *0x0204A250 == 0`. 0x0204A250 is 9 in play and 6 with the menu bar. 0x0204A264 alone is not a pause test: it is 1 for all of a new game | confirmed |
| Game mode | `gGame` main 0x02049A0C; +0 is the current GameModeBase*, and its vtable pointer tells which mode (see below) | confirmed |
| Overlays loaded | 0x020B1D54: index i loads overlay table[i] + 1; +4 / +8 a change in progress (-1 none) | confirmed |
| Hearts | `*0x027E0CE0` +0 now, +1 most, in quarters (13 hearts = 52); the train's hits come off the same | confirmed |
| Item manager | `*(*0x027E0CE0 + 0x2C)` (+0x28 holds the same pointer); fields below | confirmed (potions observed) |
| Link's position record | `*(*0x027E0CE0 + 0x40) + 0x32C` (the +0x40 pointer is in DTCM): +0/+4/+8 x/y/z, +0x30 angle. In a cutscene, `*0x027E0CE0 + 0x3C` points at the cutscene's position records (Link first) | confirmed |
| Land player record | 0x027E0478. +0x328: Phantom Zelda's player actor (position at +0). PlayerLinkActor +0x80 (0x027E064C) is 0 while Link is out of the view | confirmed |
| Train record | 0x027E0478 on the train: +0x34 the current speed in preset units (-193 at full ahead); position around +0x34..+0x48, moving every frame; whistle cord pull `*(*(0x027E0478 + 0x58) + 0x33C)` (0..8) | confirmed / observed |
| gSaveManager | Rev 0 0x020B6288, Rev 1 0x020B62D0. Player name at +0x21C +6 (UTF-16; also at 0x020EC5F8) | confirmed |
| Room draw matrix | `*(*0x02049990 + 0xA4)` (3x4 fx32, Rev 0 = Rev 1); equals NNS_G3dGlb's camera wherever both were read (section 3.3) | confirmed |
| NNS_G3dGlb (DTCM) | 0x027E0208: +0x08 projection 4x4, +0x4C camera 4x3 | confirmed |

**Touch-screen UI mode values:** 1 field, 2 map view, 3 rail map, 5 Collection, 6 menu bar, 7 Crested Door panel, 8 rail
map from the menu bar, 9 Spirit Flute, 15 name keyboard, 16 shop counter, 17 rabbit catching.

**Game mode vtables** (the pointer objects hold; the decomp's `_ZTV19GameModeTitleScreen` symbol is 8 bytes before):

| Mode | Rev 0 | Rev 1 |
|---|---|---|
| Title | 0x020C5A48 | 0x020C5A88 |
| File select | 0x020D1D6C | 0x020D1DAC |
| Adventure | 0x020D7B48 | 0x020D7C68 |

**Item manager fields:**

| Offset | What |
|---|---|
| +0 | equipped item: 0 Whirlwind, 1 boomerang, 2 whip, 3 bow, 4 bombs, 5 Sand Wand |
| +0x10 | Rupees (u16) |
| +0x16 | Tears of Light |
| +0x17 | small keys |
| +0x1A | arrows |
| +0x1B | bombs |
| +0x1C | potions |

### 3.2 Actors and map objects (Rev 0 = Rev 1)

- **gpActorManager** (`*0x027E0CE4`): +0 the table of actor pointers, +4 its end.
  - Actor: +4/+8/+0xC position; +0x58 flags (1 alive, 2 shown, 0x100 held / grabbed); +0x90 profile.
  - Profile: +0x20 FourCC. **+0x16 is a kind byte: 2 = creatures and enemies** (boars WDBA / WDRD, birds TBRD,
    bandits...), **8 = scenery** (signals TRSG, crossing signs). Confirmed on the train.
- **gpMapObjManager** (`*0x027E0CE8`): same table shape.
  - Object: +4/+8/+0xC position; +0x16 state (s16); +0x1C flags (bit 0 = active); +0x3C profile.
  - Profile: +0x10 FourCC, +0x14 base FourCC.
- **People.** Every actor built on `ActorCharacter` has its talk part at +0x12C, with the vtable ActorCharacter_12C (Rev 0
  0x021131E4, Rev 1 0x02113324). Testing `*(actor + 0x12C) == that vtable` finds every person you can talk to.
  Confirmed: Speak works on all of Aboda's people this way.
- **What Link carries:** an actor with `(flags & 0x101) == 0x101`, within 1 unit horizontally of Link and 0.3-3 units
  above him.
- We found the IDs by LZ10-unpacking every `Map/*/map*.bin` and searching for the FourCCs (byte-reversed: "APOD").

**Catalogue** (confirmed in play unless marked):

| ID | What | States / notes |
|---|---|---|
| KNBN | sign (map object) | Read |
| SPTB | stamp station (map object) | Stamp |
| POST | mailbox (actor) | Check |
| STNE / TSUB | rock / pot (map objects; state 0 = liftable) | once set down they become actors NSTN / NTUB |
| KOKO | cucco (actor) | liftable |
| TRES / TRLS | chests (match the ID or the base ID) | states 2-3 closed, 8 opened (`MapObjectChestBase::func_ov031_021037d0`) |
| ZLSL | Zelda's spirit, before the Tower | Speak |
| PHTM, PMTB, PMTC, PMTD | Phantoms: plain, Torch, Warp, Wrecker | the one Zelda is in is alive but not shown: `(flags & 3) == 1` |
| PHEY | Phantom Eye | Tower rooms 12, 14, 16, 30, 33 and 36 (with the Warp Phantom) |
| SZKU | Tear of Light | |
| SKDI | torch (map object) | +0x16: 1 lit, 2 after the Whirlwind |
| SWHT | crystal switch (map object) | +0x16: 0 not struck, 1 struck |
| DRTW | two-ringed door, one object per half | +0x16: 0 free, 1 held, 2-3 opening, 5 open |
| DOPA | Crested Door (map object) | +0x50 (u32): 0 closed, 3 waiting for a symbol, 5 checking, 6 / 7 opening, 4 open |
| PSBK / PBK2 / BLCK | push blocks 1x1 / 2x2 (actors), fixed block (map object) | Tower floor 18 = d_main room 17 |
| RB1T | rabbit (10 per realm in `Map/t_area*/map00.bin`) | RBRT is the realm's rabbit manager (never seen), RBNT the net |
| CLLT | someone who calls out over the map | NPCA entry +0x18 is a flow label (section 5.6) |
| STTG / SPTG / PCTG | Target Range signs / standing boards / balloons | section 4.5 |
| TRSP | the Spirit Train's own actor | its position is NOT the train's: it sits near the origin |
| SPID | never seen, never moves | skip it when looking for targets |
| CNBL | the train's cannonball | flies to the tapped spot |
| ITTD ITBM ITWP BOMB AROW RLST | Whirlwind, boomerang, whip, bomb, arrow, Sand Wand effect | seen after each item's use |

### 3.3 The camera, and putting a world point on the touch screen

**Projection** (our `st_project()`), in row-vector convention:

- `c` is the 4x3 camera: c[0..8] are the rotation rows, c[9..11] the translation. `p` is the 4x4 projection.
- view = world * R + t; clip = view * P.
- On screen: `sx = (clip.x / clip.w + 1) * 128` and `sy = (1 - clip.y / clip.w) * 96`. Reject points with
  `clip.w < 0.01`.

**NNS_G3dGlb can hold an identity camera (confirmed).** Right after a state load, and in the Tower of Spirits always
between frames, the global camera at 0x027E0208 + 0x4C is the identity. Projecting through it puts everything far off
the screen (Link came out 280 px off). Our fallback order:

1. The Glb camera, unless it is the identity (c[0], c[4] and c[8] all within 0.01 of 1, and
   |c[9]| + |c[10]| + |c[11]| < 0.01).
2. The camera noted during Link's own control this frame or last frame. We copy it inside the hook from 3.4, where the
   game's camera is live.
3. **The room's draw matrix** `*(*0x02049990 + 0xA4)`.
   - Accept it only if every row has squared length 0.8-1.2 (a real rotation) and it isn't the identity.
   - Use it with the last real projection. If there is none, use this field perspective (raw fx32):
     `{29381,0,0,0, 0,39172,0,0, 0,0,-4099,-4096, 0,0,-4098,0}`.
   - This matrix follows the camera at once; a copy kept from an earlier frame lags, and stops at a teleport.
4. The last real camera kept.

**The game reads back the clip matrix** (registers 0x04000640-0x0400067F). NNS billboards (`G3d_SBCRender_007`) read it
and load it back as the projection; in Phantom Hourglass the reader is main 0x02019C14, 16 reads a frame.

If your port changes the projection or framing for widescreen or HD, the read-back must still return the game's own
position x projection, without your changes. Otherwise the change is applied twice: in our boss arenas, billboards (the
bombs on their flowers) were drawn small and pulled toward the middle. Our fix is in `runtime/src/gpu3d.c`, at the 0x640
read.

**View tests (observed):**

- `itcm:01ffd640`: a sphere against the camera's four side planes, stored at camera +4, 12 bytes each (s32 d, s16 normal
  x3).
- `itcm:01ffd43c`: world to screen.
- `ov000:0207fd9c`: the map view rectangle, once per map load.

### 3.4 Moving Link without a stylus (confirmed)

Link's touch movement is `UnkStruct_027e0ce0_40_Base_14::func_ov017_020be44c`. With no stylus down, its update calls
`func_ov000_02096af4` (Rev 0 0x02096AD4, Rev 1 0x02096B28) from 0x020BE554 (Rev 1 0x020BE594). StraDaMa's D-Pad Patch
for the DS game pointed us here.

Wrap that call, and act only when the return address is that call site (r0 = `self`). After the original runs, write:

| Field | Value |
|---|---|
| `self + 0x3C` (u32) | the stylus's distance from Link in px (16.16): under 6 stands, 6 walks, 7 jogs, 8 and up runs. We use 0x60000 for a light tilt (< 0.45), 0x70000 for a medium one (< 0.7), 0x5F0000 at full tilt |
| `self + 0x44` and `self + 0x46` (u16) | the world angle |
| `self + 0x40` and `self + 0x5C` (u16) | 0 |

To turn a stick direction (sx right, sy down) into a world angle through the camera c[] (3.3):

```
vx = sx; vy = -sy; det = c0*c7 - c6*c1
dx = (vx*c7 - c6*vy) / det;  dz = (c0*vy - c1*vx) / det
angle = atan2(dx, dz) * 65536 / (2*pi)
```

Two side effects worth using:

- The no-stylus branch runs every game frame in which Link can be moved. If it hasn't run for more than 4 frames, Link is
  in a message, a cutscene or similar. This is our "talking" test.
- The hook runs in the game's own context once a frame, so it is a safe place to call game functions for tests.

### 3.5 Touch timing (confirmed)

- **The game reads the stylus every other frame (30 Hz).** A 2-frame tap can fall between reads, and a release can be
  seen up to about 3 frames late. Our taps are 4 frames down and 3 up, after the pen has been up at least 4 frames. The
  name keyboard needs 4 down and 4 up.
- **A tap while Link is running is read as steering and lost.** Stop him for 8 frames before a tap on a thing (4 wasn't
  enough at full speed).
- **After the tap, don't steer Link with the stick.** That cancels the game's own walk to the thing. Hold the stick off
  until it is let go, the action has happened, a message opens, or 90 frames pass.
- **Roll** is "tap twice where you want to roll": two 3-frame taps, 3 frames apart, after 2 frames of no touch.
- **Throws** go farther for a farther tap, up to a limit. On Aboda's rock, a 48 px tap sideways threw 1.22 units, and
  64 px or more threw 1.50-1.56. We tap 80 px out, stepping back toward Link while the spot is off the screen or on a
  button.
- **Items:**
  - The bow is drawn while the stylus is down and fires on release: a 4-frame tap never fires, a 10-frame one always does.
  - The boomerang's path starts on Link.
  - The Sand Wand raises sand where the pen goes, so its line starts where you aim.
  - The Whirlwind is a tap toward the target, then a long blow (we give 50 frames of microphone).
  - Holding DS R readies the equipped item, the same as tapping its icon.

### 3.6 Reading the touch screen's buttons from OAM

- **Find the touch engine first, every frame.** Which engine draws the touch screen follows POWCNT bit 15 (screens
  swapped). In scenes with 3D on both screens it changes **every frame** (section 5.4).
- **Our button finder** collects the touch screen's shown sprites (attr0 mode != 2) and joins touching pieces into one
  box. It also reads background layers, split by colour family, so two buttons side by side stay two. See
  `sprite_targets` / `bg_targets` / `tidy_targets` in `assist_st.c`.
- **Is a spot on a button?** (`touch_sprite_at`): it is if any shown, non-OBJ-window sprite's box (doubled for affine
  double-size) covers the spot, within a margin of m px. We use this to keep taps meant for the 3D view off the DS's own
  buttons (section 4.8).
- **Measured layouts:**
  - Menu bar (UI 6): the panel and frame are one tile each, repeated (e.g. 359 x6 and 375 x3). The buttons' tiles aren't
    repeated in the row.
  - Collection (UI 5): a letter's page is a sheet of 64x64 sprites; a list's rows are strips of 64x32 sprites; the page
    arrows are palette 12.
  - The Collection also keeps BG0 as a full-screen sheet at priority 0, alpha-blended at 0% (BLDALPHA 0x1000, BLDCNT
    0x3E41) for its fades. The DS never shows it, so ignore it.
  - Counters: the DS draws Tears of Light and keys on the **map** screen (UICounterManager, ov024). There are three 16x16
    Tears slots at its top right, about 15 px apart, and one 16x16 key icon per small key at its bottom right (y
    160-184), about 11 px apart.

---

## 4. Touch gimmicks on buttons

Everything here is in `runtime/src/assist_st.c`, with comments. For each one: what the DS does, what to read, how we
drive it, and the traps.

### 4.0 The Action button and its prompt (the base for most of these)

`st_choose_target` builds, each frame, one list of things Action can act on, from both managers:

| Thing | How it's recognised | Verb |
|---|---|---|
| People | the ActorCharacter_12C test | Speak |
| Signs | KNBN | Read |
| Stamp stations | SPTB | Stamp |
| Mailboxes | POST | Check |
| Rocks and pots | STNE / TSUB in state 0, NSTN / NTUB | Lift |
| Cuccos | KOKO | Lift |
| Chests | TRES / TRLS in state 2-3 | Open |
| Crested Doors | DOPA with +0x50 == 0 | Check |
| Two-ringed door halves | DRTW in state 0 | Grab |
| Push blocks | PSBK / PBK2 | Grab |
| Zelda's spirit | ZLSL, shown | Speak |
| Phantom Zelda's shield, from a ledge | section 4.6 | Ride |

**Choosing which thing:**

- Reach: 3.2 units for Speak; 2.4 for Read, Stamp and Grab; 2.6 for Check; 2.0 otherwise.
- Skip anything more than 2 units above or below Link (another floor).
- Direction: the stick's, else the way Link faces, measured **on the screen** (project both points with 3.3).
- Score = distance x (1.7 - cos(angle)). Skip things behind or beside Link (cos < 0.25) unless they are within 0.9
  units.
- Multiply the current target's score by 0.7, so the prompt doesn't flicker between neighbours.
- Add 3 to Zelda's spirit's score: she walks at Link's side, so anything else in reach comes first.

**Acting.** Action taps the thing's projected spot, a little above its feet, and the game walks Link over and does the
rest. Use the timing in 3.5. The heights we tap at (units above the feet):

| Thing | Height |
|---|---|
| People | 0.7 |
| Rocks, pots | 0.4 |
| Cuccos | 0.3 |
| Two-ringed door halves | 0.7 |
| Crested Doors | 1.2 |
| 2x2 blocks | 1.0 |

### 4.1 Push blocks (PSBK 1x1, PBK2 2x2; fixed BLCK)

**On the DS** (dungeon tip 156): you tap a block, Link walks to it and holds it, and round octagonal arrow icons appear on
the touch screen on the sides it can go. A tap on an arrow moves the block one square, and holding there keeps it going.
Measured on Tower floor 18 (d_main room 17).

**Letting go (confirmed, measured on a Tower floor 2 save):**

- It takes the stylus **held 12 frames on walkable ground 30-60 px beside Link**. He then steps off.
- A short tap there does nothing. So does a touch on a wall, on Link, or anywhere he can't walk.
- A touch on an arrow moves the block again. Players pressed B to let go and moved the block instead.
- The DS's B only hides the arrows and leaves Link holding on, unable to walk.

**Finding the arrows:**

- At the moment of the grab, take a snapshot of the touch screen's shown sprites, keyed by (y, x, tile). The game
  rebuilds its sprite list in a new order every frame, so the list order is no help.
- The arrows are the sprites that are new since the snapshot, with pieces within 2 px joined.
- Keep boxes 20-44 px on each side, within 110 px of Link's projected spot.
- They use tiles around 152-158, in palettes 6, 7 and 11.
- They vanish while the block slides and come back after.

**Our controls:**

- **Grab:** Action on the block.
- **Push or pull:** the stick (tilt over 0.45) taps the arrow whose direction from Link best matches the stick (cos >
  0.6). The tap is 5 frames down and 3 up. A 14-frame cooldown counts down only while the arrows are up, so a held stick
  keeps the block going.
- **Let go:** Action, roll or the sword. We try spots in this order:
  1. The floor squares beside Link's own: the one away from the block first, then those to either side, never the
     block's own way. Blocks sit on squares centred on .5. Skip a square if a BLCK, PSBK or PBK2 is on it (half-size 1.0
     for PBK2, 0.5 for the others).
  2. Spots 32 px, then 52 px, around Link on the screen, at 0, ±90, ±45, ±135 and 180 degrees from the direction away
     from the block.

  Skip any spot within 20 px of an arrow or the block, on a button, or off the screen. Each try is a 12-frame hold and 3
  frames up, with 20 frames between tries.
- **Done:** once the arrows have been gone for 4 frames after a touch. If they go without one, the block is sliding: wait
  up to 40 frames.

### 4.2 Crested Doors (DOPA)

- **Where:** Tower floor 10 (scene 19 room 9, symbol Z) and the Ocean Temple (`f_water2`, scene 50 room 2).
- **States**, at +0x50 (u32):

  | Value | Meaning |
  |---|---|
  | 0 | closed |
  | 3 | waiting for a symbol (touch UI 7, "draw the symbol that sleeps in this room") |
  | 5 | checking the drawing |
  | 6 / 7 | opening |
  | 4 | open |
- **Set-state function:** `func_ov033_0211aa0c` (Rev 0 0x0211A9EC, Rev 1 0x0211AB2C). Our harness uses it to close a door
  a late save has already opened. The object's update is `MapObjectUnkDOPA func_ov033_0211a1ac`.
- **Trap: the symbol is judged when the pen lifts.** A symbol made of separate straight strokes fails if the pen lifts
  between them, so build straight-line symbols as **one** stroke:
  1. The first press puts the pen down at the cursor.
  2. Each later press draws straight to the cursor (4 px per frame), with the pen staying down at the corner.
  3. The final lift submits the symbol.
- **Our controls:**
  - The stick moves a pen cursor at 0.35 + 4.2 x tilt^2.2 px per frame, so it's slow near the middle for detail.
  - Action held draws freehand.
  - Spin adds a straight segment.
  - Roll lifts the pen (submit or cancel).
  - Input is accepted only while +0x50 == 3, not over a message, and not while the door opens.

### 4.3 Rabbits (RB1T)

**From the train.** On the DS, a tap on a rabbit throws the net. We treat rabbits as cannon targets ranked above
everything else (section 4.8). They are small, so tap the body 0.2 units above the feet, not the marker spot.

**The catching screen (UI 17).** The train stops and a rabbit hops about a field on the touch screen for a few seconds.
The corner frames and the clock are pictures, not buttons.

- Aim at its **feet**: the net lands where the tap meets the ground.
- **It hops, so lead it.** Smooth its screen velocity (v = 0.85 v + 0.15 x the frame's movement) and tap at position + v x
  32 frames, clamped to 8-248 x 8-184.
- Measured on a Forest Realm rabbit: a lead of 30-40 frames caught it on the move, 0-22 only when it stopped, 55 never.
- Once it's caught, the message's page turns with A / B.

**Caught flags:** `SaveManager_00` +0xB78 +0x20, 50 bits. A caught rabbit's bit makes it remove itself when the map
loads (confirmed). Our harness clears a realm's 10 bits (`& 0x3FF`) to set up a test.

### 4.4 Torch, Warp and Wrecker Phantoms, and Zelda's other targets

On the DS, a line drawn from the swirl at Phantom Zelda's feet and **lifted on** a thing acts on it. Walking her into the
thing doesn't (confirmed on floor 9 for the torch).

| She is in | Target | What to look for | Tap height (units) | Result |
|---|---|---|---|---|
| Warp Phantom (PMTC) | Phantom Eye | actor PHEY, `(flags & 3) == 3` | 0.5 | she warps to it |
| Torch Phantom (PMTB) | unlit torch | map object SKDI with +0x16 != 1 and +0x1C bit 0 set | 0.6 | it lights (+0x16: 1 lit, 2 after the Whirlwind) |
| plain Phantom (PHTM) | crystal switch | map object SWHT with +0x16 == 0 | 0.3 | she walks there and strikes it (0 -> 1); confirmed on floor 2 |
| any | free half of a two-ringed door | map object DRTW with +0x16 == 0 | 0.7 | see 4.7 |

Only the plain Phantom's sword has been measured on switches so far.

**Drawing the line as the stylus does:**

1. Pen up 2 frames on the swirl.
2. Pen down 4 frames at (swirl x, swirl y + 2).
3. 16 one-frame steps to the target.
4. Hold 4 frames on the target.
5. Lift (3 frames).

Then leave her alone while she walks the game's own path to it, so she finishes what she came for. We hold the stick
off for up to 90 frames, and longer while her path list is non-empty and the stick is idle.

**Which Phantom she is in:** the Phantom actor (PHTM / PMTB / PMTC / PMTD) that is alive but not shown,
`(+0x58 & 3) == 1`. On floor 9 the possessed Torch Phantom's flags were 0x14019; the free ones' ended in 3.

**Trap:** after a stair, the new floor has no actor for the Phantom she is in. Her own object (`*(0x027E0478 + 0x328)`)
has byte +0x80 = 1 while she is in a Phantom, but it drops to 0 for about 17 frames while the room loads. Keep the kind
she went in as until that byte has been 0 for about a second.

**Wrecker (PMTD):** she rolls, so put her steering point 6 units ahead instead of 2 (4.6), or she slows down for it.

### 4.5 The Goron Target Range

The train's cannon shoots signs, balloons and standing boards, and **Goron faces cost points**. The range is scene
index 60 in our warp list.

- **Score:** u16 at 0x02178534 (mirrors at 0x022DAC18 and 0x02369440). A Goron face costs 30; the maximum is 2560.
- **Balloons (PCTG) and signs (STTG):** the type is the low half of +0x6C. **Type 2 is a Goron face: never aim at it.**
  Types 0 and 1 are targets. In one run, 10 of 15 penalties came from shots at type-2 signs.
- **Standing boards (SPTG):** +0x68 (s16) is the turn: 0 shows the target, 0x8000 a Goron face. Aim only while it is
  within ±0x3000 of 0. Type-4 boards turn while a ball is in flight. We haven't found the real turn field for those, so
  some shots still land on a face.
- **Choosing a target:** this goes through the cannon's targeting (4.8):
  - kind-2 actors within 36 units of the camera's position;
  - the camera's position is -(t x Rᵀ) from the camera matrix (TRSP isn't where the train is);
  - ranked by how close the projected spot is to (128, 80);
  - the marked one is kept unless another is clearly nearer (900 px² of hysteresis).

### 4.6 Phantom Zelda walked by stick (ov093)

**On the DS:**

- You touch the swirl at her feet and draw a path with the stylus held. She walks it when the stylus lifts.
- A bottom-left icon (a 32x32 face in a ring of arrows) turns the view to her and back.
- "Call" slides in above it once she is away and stopped, and brings her back.

**The facts we built on (confirmed):**

- **State machine:** `ov093:02172858`, with 0 = standing and 6 = walking a path; changes go through
  `02170fe4(states, n)`. **Her standing state starts a walk by itself whenever her path list has points in it** (it asks
  `02170520`, which answers 6).
- **The walk's step:** `ov093:0216b040` (Rev 1 0x0216B1C0).
  - Registers: r0 = new angle (out), r1 = her path record, r2 = her position, r3 = her speed.
  - On the stack: the turn rate, the velocity (out), her angle, "moving" (out).
  - It heads for the current point via `ov000:0205d850` (velocity and turn). At the last point it calls `ov093:02169588`,
    which clears the list.
- **Her path record P:**

  | Offset | What |
  |---|---|
  | +0x10 | == 0x027E0478 |
  | +0x880 / +0x884 / +0x888 | points: begin, end, capacity 100 (VecFx32, 12 bytes each; storage at +0x3D0) |
  | +0xAE8 / +0xAEC / +0xAF0 | per-point offsets: begin, end, capacity 100 (s16 x3, added to each point; storage at +0x890) |
  | +0xAF8 | the current point (u16) |

  Drawn points are every 0.5 units.
- **Finding P without the hook:** scan in 4-byte steps from her actor's address - 0x2000 to + 0x6000 for a record where
  `+0x10 == 0x027E0478`, `+0x888 == 100`, `+0xAF0 == 100`, `+0x880 == P + 0x3D0` and `+0xAE8 == P + 0x890`. The step's r1
  confirms it.
- **Her position:** `*(0x027E0478 + 0x328)`, VecFx32 at +0. Her facing is the u16 at position + 0x24.

**Free move** (our "Free move": the Zelda key hands the stick to her and back). We wrap the walk step:

- **Starting from standing:** write 3 points 0.5, 1.0 and 1.5 units ahead in the stick's world direction (the conversion
  in 3.4), set +0xAF8 = 0 and set the end pointers. Her standing state starts walking on its own.
- **Each step while the stick is pushed:** clamp the current index to n - 2, and overwrite that point with a spot 2 units
  ahead of her (6 for the Wrecker), so she never reaches it. Halve r3 for a light tilt (< 0.55).
- **Stick let go:** set the current index to n - 1 and write her own position there. The game ends the walk where she
  stands, as at the end of a drawn path.

The game still does everything else on the way: walls, switches, enemies, her animation.

**Default move** (the DS's way, with the stick as the pen):

- A press of the Zelda key arms the pen; the stick then draws her path from her feet while Link stands.
- The pen moves 0.03 + 0.09 x t² units per frame for a tilt t above 0.3 (about 7 units a second at full tilt).
- Each time the pen is 0.5 units from the last point, a point is added (up to 99) by writing her list directly. The game
  then draws its own pink line.
- While the path is drawn she waits: the step wrap sets +0xAF8 = 0 and r3 = 0, and restores her facing afterwards.
- After 6 frames of an idle stick the stroke ends and she walks it.
- If the pen ends within 1.2 units of a target from 4.4, we empty her list and draw the stylus line to the target instead.
- The pen stays on the screen: if a step would take it off, only the part along the edge is kept.

**Hiding the drawn path in free move.** Wrap `ov093:0216b5ec` (Rev 1 0x0216B76C), which draws the line on the floor
(calling 02165880 / 02165A10, a 3D strip), and `ov093:021691c0` (Rev 1 0x02169340), which draws the diamond at its end.
Skip both while the port fills her path from the stick; otherwise the line we write shows. We found both as the ov093
functions that run only while she walks a path (a call-trace build).

**The view icon and "Call", from OAM:**

- Look at shown touch-screen sprites with x < 56 and y > 112. Those with y0 >= 144 form the view icon.
- The face is the 32x32 square sprite (shape 0, size 2); the ring is the rest.
- **While the view is on Zelda, the face is drawn in the ring's palette.** So "face palette == ring palette" means the
  view is hers.
- Accept the icon only if it is at least 20x20 and inside x 0-56; otherwise it may be a message box.
- "Call" is the group above it, at least 20x12. We tap it after the key has been held 20 frames.
- The game hides the icons for a moment while the view pans, so only give her up after about 90 frames without them.

**Riding her shield:**

- **Getting on:** from a ledge 0.6-6 units above her and within 3 units, a tap on her (1.5 units up) makes Link jump
  aboard (tower tip 34). The Tower's lava lies 4.9 units below its floors (floor 4).
- **Aboard:** Link is within 0.9 units of her horizontally and 0.9-3 units above. The game hides her icons while he
  rides.
- **Getting off:** a double tap where he should land (dungeon tip 78). It works **only when she is right against a
  ledge**: from 0.3 units further out, no spot works.
  - Measured: a tap 40 px from Link lands nowhere; 53 px reaches the ledge.
  - We tap 56 px from Link in the stick's direction: up 2, down 3, up 3, down 3, up 4 (frames).
  - Keep her still for 40 frames first. If she walks on, she carries him past the spot and he stays aboard.
  - If he hasn't moved after 90 frames, we tell the player to bring Zelda right up to a ledge.

**Is a screen spot on her?** Her armour runs from her feet to 2.4 units up. The game's touch area is a little wider than
her picture: a tap 11 px below her feet still went to her.

### 4.7 Two-ringed doors (DRTW; Tower floor 1, by the stairs)

- Each half is a map object. +0x16: 0 free, 1 held, 2-3 opening, 5 open.
- On the DS, a tap on a ring makes Link take hold of it (state 1). Once Zelda holds the other half's ring (a line from her
  swirl to it, 4.4), both push the door open (2, 3, then 5).
- A tap on the half's own spot, 0.7 units up, reaches its ring (measured with a player's save state).
- We offer "Grab" on a free half to Link (4.0) and to Zelda's line (4.4).

### 4.8 The train: cannon, lever, switch, whistle and looking around

**The touch screen while riding** (DS px, confirmed):

- **Gear lever.** Handle sprites in palette 8, at x 200-215. The handle's y is 70 / 86 / 103 / 122 for notches 0-3 (fast,
  slow, stop, reverse, top to bottom); the knob is 16 px below.
  - To shift one notch, drag at x 242 from the current notch's y + 16 to the next one's y + 16: 3 frames down, 8
    one-frame steps, 3 frames held, 3 up.
- **Track switch.** When a fork is near, its arrows appear: 4 or more palette-12 sprites at x 70-180, y 160-191.
  - **Tapping the arrows does nothing.** You slide the handle (palette-10 sprites above the arrows, x 60-200, y 120-191)
    44 px left or right. The game's own lesson says "Slide the handle left or right to switch it".
- **Whistle.** The cord hangs at x 237 from the top.
  - Pull from (237, 24) down to (237, 100) in 6 steps, hold as long as the button is held, then release.
  - The pull strength is `*(*(0x027E0478 + 0x58) + 0x33C)`, 0-8. Pulling to y 90 or lower gives 8 of 8; our old y 66
    gave 5, half a whistle. It goes by how far the stylus is from where it took the cord.
  - `+0x338` counts the frames it has sounded (30 a second). Past 150 the game ends the whistle (-1) until the cord is
    let go and pulled again.
  - What listens asks for a strength (Rev 0, ov026 `0x02131F78`: position, range, "more than"): cows (`0x02128ACC`)
    all 8 within 4 units for more than 3 frames; whistle signs, TRGW (`0x021045F0`), 7 or more for 3 frames. A Warp
    Gate (ov090 `0x02171B38`) takes any pull within 10 units, but is lit only while the whistle sounds.
- **Route:** tap (15, 181). **Menu:** tap (225, 181). Both begin to take touches at about y 166; Route ends
  before x 34 and Menu begins between x 198 and 201 (measured, USA). A tap between them fires the cannon.
  - On the first ride, Alfonzo's lesson (scene t_tutorial), the game shows no Route button and a tap there does nothing.
    While he talks the game stands: the stylus moves neither the switch nor the lever.
- **Looking around:** a drag that starts at (128, 96). We move it by the right stick, 3 px a frame in x and 2 in y,
  clamped to x 40-210, y 30-150.

**Cannon targets (confirmed).** A tap on the view fires, and the ball (CNBL) flies to the tapped spot.

- Targets are actors with profile kind 2 (+0x16), shown and alive, except TRSP and SPID.
- RB1T rabbits are always included and ranked first.
- Target Range faces are left out (4.5).
- Only within 36 units of the camera's position. The train's own actor sits near the origin, so don't measure from it.
- **Trap (confirmed):** a tap at the Route button's spot opened the rail map mid-ride. Our fix tries points on the
  creature's body at 0.6, 0.3, 1.0, 0.05 and 1.4 units above its feet, and uses the first that is on screen (6-250 x
  6-186) and clear of every touch-screen sprite by 3 px (lever, whistle, Route, Menu, switch). If none is clear, the
  creature isn't offered.

**Speed** (TrainSpeedPreset, section 1):

- The getter is three instructions, `ldr r1,[pc,#4]; add r0,r1,r0,lsl#6; bx lr`, followed by the table's address. That
  makes the presets 0x40 bytes apart, with index 0 the Default preset.
- The Default preset is {reverse -143, 50; stop 0, 0; slow 115, 50; fast 193, 20} as {speed, acceleration} pairs,
  followed by 0 at +0x20 and the slow-down (12) at +0x24.
- The game reads the preset live every frame, so scaling it in RAM while ov026 is loaded takes effect at once.
- We write only over the DS's own values (or our last ones), and leave the Dark Realm's and the demon train fight's
  presets alone: their timing is the puzzle.

### 4.9 The rail map: routes and waypoints (UI 3, and UI 8 from the menu bar)

**On the DS** you draw a route with the stylus from the train along the tracks; the game then names the destination and
offers GO! / CANCEL.

**What to read:**

- **The train icon:** a shown 16x16 sprite (shape 0, size 1) whose tile number is 51. Its centre is (x + 8, y + 8).
- **The track layer is BG1**: lines only, no icons over them. Its opaque pixels are the tracks.
- **From the menu bar (UI 8),** places, dashed tracks and the back arrow are all sprites.

**Drawing a route:**

- Run Dijkstra over the 256 x 192 pixels with 8 neighbours. A step onto a track pixel costs 1 (x1.414 diagonally); a step
  off the tracks costs 25. So the route crosses an icon's gap but never cuts across country.
- Play it back as one stroke:
  1. Pen down on the train for 4 frames.
  2. About 3 px per frame along the path, capped at 120 frames plus 60 per waypoint.
  3. 4 frames on the station, then lift (3 frames).

**Waypoints** (for routes that must go a particular way):

- **Finding forks:** a fork is a track pixel where a ring of radius 7 around it (56 samples) crosses 3 or more separate
  runs of track.
  1. Group hits within 14 px, and keep groups of 3 or more hits.
  2. Snap each group to the nearest track pixel.
  3. Drop forks within 6 px of a station.
- Choosing a fork adds it to the list, in order; choosing it again removes it.
- The route goes train -> waypoint 1 -> ... -> station, all as one stroke.
- Don't offer forks while the GO! / CANCEL pop-up is up: boxes 50-90 x 24-50 px with y0 between 80 and 130.

**Traps:**

- Don't look for answer bubbles on UI 3 or UI 8. A station's 8x8 marker beside its row of flags passed for an answer's
  tail and bubble, and once hid GO! / CANCEL.
- On UI 8, three places passed for answers and trapped the focus.

---

## 5. Engine fixes

### 5.1 Save and Quit hang: a thread re-created on a finished thread's record (confirmed)

**The cause.** Saving, Save and Quit, and loading a file each start a worker thread. The worker runs to its end through
`OS_ExitThread` (return address 0x02026C64). Later the game calls `OS_CreateThread` (main 0x02026BA4) **on the same
OSThread record** again, which is normal for the game.

Anything that keys per-thread state by the record's address must drop the old entry when the record is reused. Our
threads were coroutines found by the record's address, so the new thread resumed the old one's parked coroutine inside
its exit path. The result was a jump to 0, a call into the heap, and a crash or hang.

**Our fix** (`runtime/src/threads.c`, `hle_os_create_thread`): wrap OS_CreateThread. Before the original runs, drop any
coroutine keyed by r0 (the record) that isn't the current one. The new thread then starts fresh at its entry.

An emulator-hosted port probably can't hit this, but it's worth knowing if you key anything by OSThread address.

Related addresses:

| What | Address |
|---|---|
| OS_SaveContext / OS_LoadContext | main 0x020270F8 / 0x02027144 |
| CP_SaveContext / CP_RestoreContext | 0x0202E508 / 0x0202E548 |
| OS_IrqHandler / OS_IrqHandler_ThreadSwitch | ITCM 0x01FFBD70 / 0x01FFBDC8 |
| OSi_ThreadInfo | DTCM 0x027E0860 |
| Threads started at boot (entry points, observed) | 02031C0C, 02013E44, 0203266C, 02027010, 0200645C, 02001EB0 |

### 5.2 Separate Music and Sound-effect volumes

Our code is `runtime/src/st_sound.c`. All of this was confirmed by measuring the output.

**How the game sets volume.** The game plays everything through NNS sound, on 16 low-level sequence players. Every frame,
`NNSi_SndPlayerMain` (main 0x020031BC) sums each player's volume in decibels x 10 (the sound's own, the player's,
fades). When the sum changes, it sends it with `SND_SetPlayerVolume` (main 0x0202A34C; r0 = low-level number, r1 = dB
x 10) and keeps the last value sent at +0x3E of the library's player record.

**Telling music from effects:**

- Wrap `NNSi_SndPlayerStartSeq` (main 0x020032C8). r0 is the player record; the byte at +0x3C is its low-level number
  (0-15).
- If the return address is **0x02004CF8**, the call came from StartSeqArc: a **sound effect** (sequence archive).
- Otherwise it is a plain sequence: **music** (the SDAT's player 0 and the jingle players).
- Remember the kind for each low-level player.

**Applying the sliders:**

- Wrap `SND_SetPlayerVolume` and add the slider's decibels to r1, clamped to -32768..32767.
- Take the decibels from the game's own table at 0x02042BD4: 128 s16 entries, where index 0 = -32768 (silent) and 127 =
  0 dB. Use index = (pct x 127 + 50) / 100, with 100% adding 0 and 0% giving -32768. The sliders then sound like the
  game's own volume steps.
- Streamed audio counts as music: wrap `NNS_SndStrmSetVolume` (main 0x020067B4; r1 = dB x 10). There are 4 stream players
  at 0x0204658C, 0x174 bytes each; +0x15C is the last volume sent.

**When a slider moves, make the library send everything again:**

- Walk the active-player NNSFndList at 0x020453E0 (head at +0, link offset = the u16 at +10; NNSFndLink is
  {prev, next}). Write 0x7FFE into each record's +0x3E. That is never a real sum, since sums top out at 0 dB.
- Write 0x7FFE into each stream player's +0x15C.

All of these addresses are the same in Rev 0 and Rev 1.

### 5.3 Text speed (`runtime/src/hle_enh.c`, `hle_st_msg_char`)

The message window writes **one character per call** of its character step, `func_ov000_020686d8` (Rev 0 = Rev 1
0x020686B8). r0 is the window, and +0xC points at the next character (u16):

- 0 ends the text;
- 0x1A starts a control code (the player-name code is 0x1A .. 0xFE followed by a zero halfword);
- 0x0A is a new line.

The return value is the drawn glyph's, not a "done" flag. We found the step by sampling RAM while a message typed and
watching the pointer.

**Our faster text:**

1. Save r0-r15 and call the original once.
2. For each extra step (1 for Fast, 2 for Faster): if the current and next characters are both plain (>= 0x20 and not
   0x1A), restore the saved registers and call the original again.
3. Return the last call's r0.

Codes, line breaks and the end keep the game's own pace.

### 5.4 Shops: reading buttons when 3D is on both screens (confirmed; Castle Town shop, UI 16)

**How the shop draws.** Engine A draws the 3D and trades screens every frame (POWCNT bit 15). Engine B shows **the frame
before** as a captured picture: twelve 64x64 bitmap sprites (attr0 mode 3 = bitmap, size 3).

**The trap.** On half the frames, the touch screen you see is that capture, and its buttons (Quit, Buy) are not in B's
sprites. They are in **engine A's** sprites, on the frames when A draws the touch screen. A button finder that reads
whichever engine it guesses finds nothing (or the shopkeeper's words box), and the player is stuck in the shop.

**Our fix:**

- An engine is "showing a capture" if it has 6 or more shown 64-wide bitmap sprites.
- On a capture frame, keep the buttons found on the last live frame (at most 2 frames old).
- On a live frame, read the buttons from the engine that isn't showing the capture.
- On UI 16, drop anything with y1 <= 44: that's the Rupee count, which is shown, not touched.

The wares' hit boxes are the drawn wares scaled 2x about (130, 194). Open question: in our renderer the close-up 3D frame
is drawn without its wares.

The same trap hit the Tower of Spirits lobby ("Do you want to go back to the entrance?"), where the answers vanished every
other frame. We keep answers seen in the last 2 frames.

### 5.5 Billboards and the clip-matrix read-back

See 3.3. In short: whatever your widescreen or HD changes do to the projection, reads of 0x04000640-0x0400067F must
return the game's own position x projection. Billboards load it back as their projection, so any change of yours would be
applied twice.

### 5.6 Messages

- Every message is read through the loaded file's **INF1 table** (`BMGFileInfo::GetEntryINF1`, main 0x02037214, which the
  decomp calls func_02037258; `BMGGroups::Load` is 0x020372AC). So pointing one INF1 entry elsewhere rewrites one message.
  Confirmed: our PC-control wording works this way.
- **The lookup** `ov000:02067548` (Rev 0 = Rev 1) takes a file's record (its first word is the INF1 section, 0x20 into
  the file) and a message index. Wrapping it tells you which line the game just looked up.
- **People who call out over the map** (CLLT actors in the maps' NPCA lists):
  - Entry +0x18 is a flow label in a BMG's FLI1.
  - The flow's message node names the file group in its second byte (`BMGGroup_*`). That is why the two Goron calls are
    in flame.bmg although the label is in regular.bmg.
  - There are 14 calls in 7 places: village 120/182/238/239, castle_town 151/152, castle 209/212, forest 120, snow 182,
    water 236/291, flame 160/179.

### 5.7 A TrueType text font (`runtime/src/textfont.c`; shipped in our v0.9.4)

**The hook.** Every letter the game writes into a text canvas goes through **NNS_G2dCharCanvasDrawChar**, main 0x02008A0C
(Rev 0 = Rev 1; PH USA's is main 0x020296E0). Its arguments:

| Where | What |
|---|---|
| r0 | the canvas (NNSG2dCharCanvas: +0 charBase, +4 / +8 size in tiles, +0xC bpp, +0x10 the OBJ layout, +0x14 vtable) |
| r1 | the font (NNSG2dFont: +0 points at the FINF data, whose offsets are already pointers: +8 CGLP, +12 CWDH, +16 CMAP) |
| r2 / r3 | x / y inside the canvas |
| [sp] | the colour |
| [sp + 4] | the character code |

**Reading the DS glyph from RAM:**

- **CMAP** blocks form a linked list: {begin, end, method, ..., next at +8}.
  - Method 0: index = first + (code - begin).
  - Method 1: a u16 table (0xFFFF = none).
  - Method 2: n pairs of {code, index}.
- **CGLP:** +0 cell width, +1 cell height, +2 bytes per glyph, +4 baseline, +6 bpp; glyph bits start at +8.
- **CWDH** blocks: {begin, end, next at +4}, then 3 bytes per glyph (left, glyph width, advance).

**How we draw the new font.** We note each call and let the original draw as usual. A new letter that overlaps an older
one in the same canvas replaces it (the page or menu was redrawn). The call doesn't say where the canvas sits on screen,
so we find that **in the picture**:

1. Match each noted letter's own pixels, from the game's font, against the 2D picture being enlarged. This takes two
   passes: full pixels must be one colour, and most clear pixels another. An earlier one-pass test matched letters on
   blank boxes.
2. Accept the place where 3 or more letters of the canvas agree.
3. Paint the DS letters out of a copy of the picture, filling from the neighbouring pixels.
4. Enlarge the copy.
5. Draw each new letter centred on its DS letter, in its DS colour, on the DS baseline (cell top + 14, em 12.6 DS px).

Characters the font lacks (the game's own symbols) keep the DS drawing.

In PH, your project also follows each canvas's life and screen place exactly (its init / deinit / draw, the canvas clear,
and the OAM flush), which would drop cleared letters at once. We haven't done that for ST.

**Traps:**

- After a save-state load, forget the noted letters. Text already on screen stays the DS's until the next line, because
  nothing is redrawn.
- The font is RocknRoll One, under SIL OFL 1.1: ship its licence text.

### 5.8 Widescreen culling (your find; our version for reference)

Each frame, before the camera runs:

1. Check that `func_ov000_020764c0` is loaded: its first words are `E92D4FF8 E1A04000 E59410AC` (Rev 0 020764A0, Rev 1
   020764D4).
2. Read `guards = *(fn + 0x1C8)` and `table = *(fn + 0x1CC)` (Rev 0 020B2430, Rev 1 020B2470).
3. With w = the drawn 3D width in DS pixels (256 + 2 x the extension on each side), compute
   `k = (4096 x 192 + w / 2) / w`.
4. Write `*(table + 4) = k` and `*(table) = (k x k + 0x800) >> 12`.
5. OR bit 0 into `*(guards + 12)` and `*(guards + 8)`.

The top and bottom planes come from the field of view (+0xCA, with a sin/cos table at 0203E93C); the side pair is that
slope divided by k. The function doesn't run in the opening (`demo_train`), so the table stays 0 there.

---

## 6. Background knowledge

### 6.1 DS Protect (overlay 1) and the MAC address (confirmed)

**Version and encryption.** DS Protect 1.23z (version variable Rev 0 0x020C4620, Rev 1 0x020C4660), 41 functions. 16 of
them are stored RC4-encrypted, decrypted in place just before a call and re-encrypted after. The keys:

| Key | Functions |
|---|---|
| 0x2E8B | the Detect functions |
| 0xBE28 | `Integrity_*` |
| 0xC7EA | `MACOwner_*`, `ROMUtil_*`, `ROMTest_*` |

**Return values on a passing run:**

| Function | Returns |
|---|---|
| DetectFlashcart | 0 |
| DetectNotFlashcart | 1 |
| DetectEmulator | 0 |
| DetectNotEmulator | 1 |
| DetectDummy | 0 |
| DetectNotDummy | 1 |

So the "Detect" functions return non-zero when the condition holds, and the "Not" ones when it doesn't.

**`MACOwner_IsBad`** (Rev 0 0x020C19CC) calls `OS_GetMacAddress` (main 0x020282CC, which reads the 6 bytes at
**0x027FFCF4**) and `OS_GetOwnerInfo` (0x020282E8). It returns "bad" in either of these cases:

- the MAC equals a stored value (kept bit-inverted in a table at Rev 1 0x020C282C: **00:09:BF:00:00:31**) and the owner
  data matches the defaults (birthday 1/1 and a zero halfword at +0x20 of the copied info);
- **all six MAC bytes are zero**.

**The fix.** The real boot copies the firmware's MAC to 0x027FFCF4; direct-boot emulators that leave it zero fail. At
boot, we write a non-default MAC there (00:09:BF:11:22:33, from our firmware header at +0x36). Don't use
00:09:BF:00:00:31.

**What a failure looks like.** Nothing goes wrong at boot. Much later, the game calls `GetProfileFromId` for the actor
`'EFWL'` (overlay 99, MapLava), which isn't registered, and jumps through a null vtable entry from ov000 0x02097578
(Rev 1). If someone reports an "impossible" crash on a setup with blank firmware data, check this first.

**Where the checks gate gameplay:**

- at boot;
- in `CourseManager::func_ov001_020b7830`: a failed `DetectEmulator` sets `mUnk_30 = 0x1C`, which is later compared with
  scene indices in `func_ov001_020b7c08`;
- in `AdventureModeManager::vfunc_14`, for train scenes;
- in `code_020bfdd0`, `020bfeec` and `020c099c`.

### 6.2 The cartridge and the save flash (confirmed)

- **Card chip ID:** 0x00007FC2 for the 128 MiB Macronix card (0xC2 | (MiB - 1) << 8).
- **Card reads below 0x8000** go to 0x8000 + (addr & 0x1FF) in normal mode, as on hardware. The flashcart check depends on
  this.
- **The save flash is 1 MiB** (M25PE80, JEDEC 0x20 0x40 0x14), not 512 KiB. PH's is the 512 KiB M25PE40 (0x13).

**Save layout:**

| Where | What |
|---|---|
| 0xF4E00 and 0xF4E20 | the file header (two 32-byte copies) |
| each 0x2700 bytes | a save slot (slot 2 is at 0x7A700) |
| slot +0x40 | adventure flags |
| slot +0x16 / +0x18 / +0x19 | scene / room / spawn |
| slot +0xDA2 | the player's name |

The game saves by reading, comparing, writing only the changed pages (command 0x0A), then reading back to check.

### 6.3 Scene changes and warps (confirmed)

- **The request.** Every scene change goes through `UnkStruct_027e09a4::func_ov001_020b6924(const EntranceInfo *, bool)`
  (Rev 0 0x020B6904, Rev 1 0x020B6944; Thumb). It decides the overlay changes, then calls the loader
  `func_ov001_020b6758` (Rev 0 0x020B6738, Rev 1 0x020B6778).
  - ov001 is resident only while a scene loads.
  - The first load of a game mode calls the loader directly.
- **A reliable warp.** Rewrite the EntranceInfo before the request runs: scene, room 0xFF (default), spawn, isCS = 0,
  csIndex = 0xFF. All 275 playable scene / room pairs loaded and ran this way from late saves.
- **Going somewhere now, as a door does:** from the adventure update, call `func_ov000_02071000` (Rev 0 0x02070FE0, Rev 1
  0x02071014) with `*0x027E09A4 + 0x58`, an EntranceInfo (+0xC = 0 for no cutscene, +0xE = 0xFF) and type 7.
- **A door's request** is `func_ov000_02070a9c` (Rev 0 0x02070A7C). r1 is the destination's EntranceInfo; r0 is not the
  current place.
- **The realm overworlds** `t_area0`-`t_area3` don't load from such a warp on a new file. We think they need the train's
  track-position record that a real ride sets up (inferred). They do load from a save made on the train.
- **A new file** goes Adventure -> scene 47 (`f_first`, Aboda) room 10, as cutscene 1 (the prologue).

### 6.4 Two-screen scenes: measure the entrance as well as the fight

When the game draws 3D on both screens it renders two display lists, one per screen, and they don't hold the same things.
Before choosing a one-picture layout for a scene, capture **both** lists in the boss's **entrance** and in the **fight**,
because they differ:

- **The lower screen's list** has Link and the boss in most fights and cutscenes. The upper list leaves Link out in the
  Stagnox, Cragma and Skeldritch fights. So a camera that takes in what both screens showed (we use the lower list at
  scale 2, centred on the seam) works for most scenes.
- **Exceptions**, where only the upper list holds what matters and the two screens are one tall view:
  - **Stagnox** (`b_forest`): his head and antlers are in the upper list only. A lower-list camera lost his head both in
    the entrance and in the fight.
  - **Malladus** (`b_last2`): the beast is staged on the upper screen only. The lower list has Link, the floor and a few
    green flecks of the beast.
  - **Malladus's last fight** (`b_last23`): the same in his entrance (upper list only). In the fight, the seam view left
    its top black.

For those scenes we show the DS's two halves stacked into one picture: the boss is whole and there's no crease.

### 6.5 The camera after a save-state load

See 3.3. NNS_G3dGlb can hold an identity camera after a state load (and always in the Tower between frames). Anything
that projects world points (prompts, aiming, targets) needs the fallback order there, with the room's draw matrix
`*(*0x02049990 + 0xA4)` as the reliable stand-in.

---

## 7. How we test these

Our playthrough harness (`tools/harness/st_playthrough.py`) plays 19 segments from saves, using only the port's own
inputs. Each segment checks memory, prompts and pictures:

opening, aboda, train, items, flute, zelda, switch, files, savequit, blocks, mapnotes, warp, collection, crest,
phantoms, rabbits, waypoints, targetrange, shop.

Some of the checks, as examples of what to look for:

- **blocks:** the prompt says Grab, the arrows come up, the stick pushes and then pulls the block about a square each way,
  and Action lets go so Link walks away.
- **crest:** the door is closed again with its set-state function, "Check" shows over it, and Action opens UI 7. Past the
  message, +0x50 is 3. Then the symbol is drawn as one stroke.
- **phantoms:** Zelda is in a Phantom on floor 4, "Ride" shows from the ledge, and Link ends up on her shield. She carries
  him out over the lava, and a roll out there gives no jump, plus a note saying why.
- **rabbits:** the realm's rabbits are reset, a route to Rabbitland Rescue gets GO! / CANCEL (not hidden by a false answer
  bubble), and "Catch" shows over a rabbit by the track.
- **targetrange:** "Speak" over the Goron, the ride starts (`t_minigame`), "Fire" marks the targets, and the run ends back
  at the range.
- **Train speed** (a separate check, outside the 19 segments): how far the camera moved in 120 frames at full ahead,
  2.56 units at Normal and 5.18 at 2x, on Rev 1.

If any of this is useful and you want details, ask: we're happy to answer questions or point you to the exact code. Good
luck with the project!
