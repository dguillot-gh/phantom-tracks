# Notes for the phantom-tracks team, from PH-PC-Recomp

Hi! This is a short technical hand-off from the Phantom Hourglass PC port
([LinkFarore/PH-PC-Recomp](https://github.com/LinkFarore/PH-PC-Recomp)). It's the PH companion to the note our Spirit
Tracks port sent. Your project covers both games, so this one covers the PH side.

All addresses are **USA (AZEE) Rev 0**, ARM9, and were checked in our own runs. Where the zeldaret/ph decomp's function
name carries a different address, we give the one the USA ROM actually runs.

## What we took from your project

We took facts only and wrote our own code: your repo is GPL-3.0 and ours is GPL-2.0-or-later. Thank you for these:

- **Inventory layout.** ItemManager `*0x027E0FB4`:
  - ammo at `*(+0xB0)`, u16 x11 by equip slot (bombs [4], arrows [5], Bombchus [7]);
  - bag sizes at +0xB4 / +0xB6 / +0xB8;
  - potions at +0xBC, u8 x2 (0 none, 1 red, 2 purple, 3 yellow).

  We used it so our 3D item icons show the right potion in each bottle.
- **The camera's side planes.** Your PH hook is the same function we wrap (`ov000:02087070`), and we saw your note
  crediting our hook list. Nothing to change on either side.
- **Text engine.** We studied your notes on the canvas's life cycle: Init `0203dcb8`, Deinit `0203ddb8`, Draw
  `0203e16c`, the clears `020331c0` / `020294c4`, and the OAM flush `020249dc`. We wrap the same letter call you do
  (`NNS_G2dCharCanvasDrawChar`, `main:020296e0`). We draw a TrueType font (RocknRoll One, OFL) over each DS letter, and
  find the canvas from the picture instead of following its life. Your clear hooks are on our list for dropping
  cleared letters sooner.
- **Sword clashes ("RUB!").** We have your notes on Bellum (GOCT), Jolene (PRLD) and RYDM, and the
  `func_020b12ec` turn counter. We haven't yet caught one in a scripted fight, so we haven't confirmed winning one by
  buttons. **Question:** do you have a reliable way to start one, such as a save, a flag or a spot in the fight?

## What we can offer back

These are things we found while turning every touch action into a button press. They're yours to use if they help.

### Controls without a stylus
- **Walking without a pen.** Link's move state asks PlayerControl for a speed (`ov000:020b02ec`, (pen distance / 80)²,
  4096 = full) and a world angle (`ov000:020b02c8`, 0 = +z, 0x4000 = +x). With no stylus down, both fall back to the
  game's own pad mode. We wrap both to answer the stick while the touch timer (PlayerControl +0x60) is below 0.
  - The diagonals are exact; the pen walk's were up to 17° off.
  - Link stops in 0.12 units instead of 0.30.
  - Gongoron's control uses the same getters.
- **Random sword swings and rolls while walking.** If you drive a pen, a fast pen point counts as a slash:
  - The sword's touch decision is `ov000:020b0aac`. The decomp names it `020b0b0c`.
  - It fires on a circle gesture, on a tap released within 21 frames, or on speed > 0.5 within 15 frames of the fast
    time after a hold of over 21 frames (PlayerControl `*0x027E0FB8`: +0x5C speed, +0x60 duration, +0x64 fast time).
  - The roll's edge check is `ov000:020b1270`, and its only caller is `LinkStateRoll::vfunc_20`.

  We wrap both to answer "no" while our own walk holds the pen. A real stick's wobble triggered both until we did.
- **Pen-up gap.** The game reads the pen every other frame, and after a long touch it can miss a short lift. 4–5 frames
  weren't enough for us; 7–8 are. Taps right after a walk need it.
- **Carrying.** PlayerLink +0x3C (the held actor) stays set if a bomb explodes in Link's hands while he walks. Look the
  reference up the way `ActorManager::GetActor` does instead: +0x40 is the table index, the actor must be alive
  (+0x118), and its id is at +8.
- **Throw distance.** The throw flies toward the tap, farther for a farther tap, up to the screen's edge. 2 units ahead
  lands 1.1 out, 3 units 1.7, the top edge 2.5. Tapping as far as the screen allows makes bomb puzzles that need a long
  throw work (the Temple of Wind's gap).
- **Partner switch.** The control records are `0x027E0FCC` (Link) and `0x027E0FD8` + 4 (Gongoron, only in maps where he
  can join). PlayerLink +0x5D is the switch request, `func_ov023_02177fb8` decides if switching is allowed, and
  `PlayerLink::vfunc_7c(character, immediate)` switches.
- **Teleporting Link.** Writing his position gets undone by the collision sweep. `PlayerLinkBase::Teleport` (vtable
  +0x34) works.

### Map objects (MPOB types) worth a prompt
| Type | Thing | Notes |
|---|---|---|
| 10 | chest | state 8 = opened |
| 33 | boss door | one per dungeon |
| 36 | bomb flower | +8: 2 grown, 0 picked; regrows in about 8 s; a tap on it picks the bomb |
| 51 / 115 | desk / desk book | the book is always beside its desk; tap the desk top |
| 71 | pull handle | once held, the game shows an arrow button (tile 297, palette 10); touching it pulls |
| 91 | boss's Heart Container chest | state 3 closed, 8 open |
| 143 | sun crest tablet (ToOK B8) | touch modes 55 / 44 / 4 |
| 145 | crested door | state 11 waits for the drawing, 10 is its message |

### Screens and menus
- **The touch-screen mode** is u32 `0x027E077C`.
- **The shop.** The manager's pointer is `0x02183DE0` (ov031; the decomp's `data_ov031_02183e80`).
  - +0: 0 outside, 1 choosing, 2 refused (bag full or too poor), 4 leaving. +0x14 is the chosen ware.
  - A refused purchase waits for the one button at the bottom middle, the same sprite that is Leave while choosing.
- **The pause screen.** The byte at `0x02058EFC` reads 0 while it's up.
- **File screen (`mainselect`).** Message 0 (Copy) has three pages before Yes / No appear. Messages 2, 8, 17, 18,
  21–28, 30–33 and 35–37 wait for a tap on the box.
- **The Cyclone Slate's symbols** are NitroSDK pattern recognition (PRC, in ov003):
  - The prototype list is at `020fc3d8`: 200 entries, each {enabled, kind, code, correction, data, point index, point
    count, stroke count}. Points are s16 in a 64x64 box, with (-1, -1) for pen lifts.
  - Kind 64, codes 126–131, are the six frogs.
  - Drawing a prototype's own points as one stroke at about 80 DS px across is read correctly every time; at 110 px
    some frogs were misread.
  - Frog places are the GFIS actors in `Map/sea/map0N.bin` NPCA. A frog counts as found when adventure flag (9, 23 + i)
    is set.

### Sea
- **Stop / Go.** The DS's Stop is a brake on the route record (ov015 route: +0x1C 2→0, +0x20 2→0, +0x24 0→2, +0x2C
  0→24). Rewriting the route doesn't release it; only a tap on Go does. Port taps (cannon shots) that land on the Go /
  Stop panel stop the ship for good, so keep taps off touch-screen sprites.
- **Where the sea's controls take a tap** (USA, measured pixel by pixel): Menu from y 167 (x 0..55), Jump from y 169,
  Route from y 170 (x 208 on), the lever x 218 on, y 83..136. In widescreen they are drawn farther out but take their
  touches in the same places.
- **The cannon takes no shot close to the ship.** While sailing, a tap on the water beside the ship itself fires nothing:
  the lower part of the screen, from about y 100 in the middle and y 120..150 at the sides, depending on the view. The
  Cannon Game takes nearly all of these. A shot that was taken shows as a CNBL actor within 5 frames; after one the
  cannon loads for 15..45 frames and taps are lost.
- **The Massive Eye** spawns while sea course flag 60 is clear (Course `*(*0x027E0E60)` +0x268, bit 28). Clearing it is
  the clean way to replay the fight. A raw `spawn` leaves the ship stuck after the win. SBEY +0x170 counts the hits on
  each eye.
- **Fishing.** In the catch shot, Link holding the fish is the lower screen's render. The strain gauge is 2D on the
  upper screen at DS x 0..40.

### Rendering traps (any port that changes the projection)
- **The game reads back the clip matrix.** NNS's billboard draw (`main:02019c14`) reads 0x04000640 and loads it back as
  the projection. If your clip matrix includes your own zoom or framing, billboards (bomb-flower bombs) get it twice.
  Answer with position x projection as the DS has it. `ov000:020a9eb0` and ov040 `0217d6cc` read it too.
- **Two-screen fights as one camera.** Fitting a 4x4 from the upper list's clip space to the lower's, on the polygons
  both share, only held up with an outlier-dropping fit: up to 5 passes keeping what's within the median error. The
  one-pass fit failed as soon as the boss moved.
- **Lag frames in two-screen 3D** (salvage, fishing). When a frame swaps screens without a new 3D list, filing the old
  list as the other screen's picture causes flicker between views. Skip a frame whose list serial didn't change.

### Threads (if you run game threads natively)
- **`OS_CreateThread` is `main:0200d5e4`** (Thumb). If you keep a fiber per OSThread address, drop a finished thread's
  fiber when the same record is created again. Otherwise the old one resumes with a start address of 0. That was the
  "jump to 00000000" stall when backing out of Nintendo WFC Setup.

## Anything else

Glad to compare notes any time: open an issue or discussion on PH-PC-Recomp. Our `docs/TECHNICAL.md` has more detail
on everything above. And thanks for crediting our files where you used them.

— PH-PC-Recomp
