# Spirit Tracks: what was taken from PH-PC-Recomp's ST layer

A record of the pass over the Spirit Tracks parts of [LinkFarore/PH-PC-Recomp](https://github.com/LinkFarore/PH-PC-Recomp)
(GPL-2.0-or-later; commit `4797c2a`): `runtime/src/st_warp.c`, `runtime/src/assist_st.c`, `recomp/hle_st.txt` and
`recomp/hle_st_usa1.txt`. Each item is one of: **ported** here, **already present** in Phantom Tracks (done its own
way), or **deferred** to a later phase of the port plan. Nothing in the deferred list is in the tree.

That project runs its own DS runtime (C, SDL2) and reads the touch screen's drawn pixels to find buttons; Phantom
Tracks runs melonDS and reads the game's OAM and objects. So the ideas and the addresses carry over; the code does not.

## Ported

| Upstream | Here | Notes |
|---|---|---|
| `st_warp.c`: armed test warp (`ST_WARP`, `st_warp_arm`): the next scene request or load is rewritten | `games/st/frontend/src/st_warp.{hpp,cpp}`, the hooks in `st_dev.cpp` (`st_warp_scene_request`, `st_warp_scene_load`), `hooks.txt` of `bkie`, `bkip`, `bkip1`, `--warp SCENE [ROOM [SPAWN]]`, the Dev menu's Warp rows (PC and phone) | Same method: the `EntranceInfo` in r1 gets the scene, room and spawn, no cutscene. Hooked `before` (the recompiler's hook kinds), so no call of the original is needed. Differences: it only fires while Link is in a scene and the change is to a real scene (upstream has a frame delay instead), and the destinations are all 121 scenes of `st_scenes.cpp` by internal name. |

Addresses (overlay 1; each release's `functions.txt`):

| | request `func_ov001_020b6924` | loader `func_ov001_020b6758` |
|---|---|---|
| `bkie` (USA) | `020b6904` | `020b6738` |
| `bkip` (Europe rev 0) | `020b6924` | `020b6758` |
| `bkie1` (USA rev 1) | `020b6944` | `020b6778` |
| `bkip1` (Europe rev 1) | `020b6964` | `020b6798` |
| `bkij` (Japan) | `020b8144` | `020b7f78` |

(`bkie1`: the same as upstream's USA rev 1 addresses, `hle_st_usa1.txt`. `bkij`: by name in zeldaret/st's `config/jp`.)

| Upstream | Here | Notes |
|---|---|---|
| `st_goto` in `hle_st_adv_update` (`assist_st.c`): the immediate warp | `st::warp::go` / `go_now` (`st_warp.hpp`, `st_dev.cpp`), the hook `st_warp_adv_update`, the Dev menu's "Go now" (PC: the Warp row's chip; phone: the Dev page's chip) | The same call: the game's warp handler `func_ov000_02071000(mpWarpUnk1, EntranceInfo*, 7)` with the scene's `UnkStruct_WarpUnk1` (`data_027e09a4` +0x58), from a guest call (`ntr_call`, as `st_pad.cpp` calls the game). Hooked `before` the adventure update instead of after it (the recompiler has no "after" kind): the update then runs the actors (where a door calls the same handler) and finishes the frame as usual. Developer mode only. |

| | adventure update `func_ov017_020bb660` | warp handler `func_ov000_02071000` |
|---|---|---|
| `bkie` (USA) | `020bb640` | `02070fe0` |
| `bkip` (Europe rev 0) | `020bb660` | `02071000` |
| `bkie1` (USA rev 1) | `020bb680` | `02071014` |
| `bkip1` (Europe rev 1) | `020bb6a0` | `02071034` |
| `bkij` (Japan) | `020bce80` | `020726b8` |

(From zeldaret/st's `config/{usa,eur,eur1}` symbols; the adventure update also by name in each `functions.txt`. `bkie1`:
moved from `bkie` through ST-PC-Recomp's Rev 0 -> Rev 1 map; upstream's Rev 1 handler is the same `02071014`. `bkij`: by
name in `config/jp`.)

**Go now, not yet run in the game.** Per release: in a scene, Dev > Warp to > a scene > Go now; Link arrives there
without a cutscene, on foot and on the train; Go now from the title screen says "not in a scene yet" on PC (the phone arms the warp instead).

**Not yet run in the game.** The unit test (`games/st/tests/test_warp.cpp`) covers the lookup and the rewrite; the
hooks themselves need a play check per release: arm a warp, take a door, arrive; and `--warp` from a cold start (the
warp must wait for the first exit Link takes, not fire on the title or the file select).

| Upstream | Here | Notes |
|---|---|---|
| `dialogue.c`'s Spirit Tracks part (`st_patch`, `hle_st_bmg_entry` on ov000 `02067548`): Button names in text | `games/st/frontend/src/st_dialogue.{hpp,cpp}`, `st_dialogue_rules.cpp`, the hook `st_bmg_entry` on `func_ov000_02067568` (`bkie` `02067548`, `bkip` and `bkip1` `02067568`) | The same method: a message's INF1 entry pointed at a rewritten copy in port memory. Differences: done at the lookup instead of by scanning main RAM, and files named by their INF1 group (zeldaret/st `BMGGroup_`) instead of by the ROM's file names. **23 rules** (`st_dialogue_rules.cpp`): the pages, CRCs and line layout from ST-PC-Recomp `3c9ab82` (`runtime/data/dialogue.txt`), the wording rewritten for this program's controls (walking, talking, lifting, rolling, the sword, doors, shops, boarding the train). Left for the assists they describe: Phantom Zelda, the train and rail map, the rabbit net and pushing blocks; not taken: items, the menu bar, the Spirit Flute, the mic, and pages with no control in them. The setting shows for Spirit Tracks on the PC menu, the launcher and the phone. With `--dev`, each message looked up is logged with its pages' CRCs (`text: <group> <message> page <n> crc <crc32>: ...`) to write more from. |

**Button names in text, not yet run in the game.** Per release, with `--dev`: the log's `text:` lines appear as messages
show (the hook fires; the INF1 group, message and page numbers look right). Once rules exist: each rule's page rewrites
with the setting on (keyboard, controller, phone), and a save-state load with it on.

## Already present (no port)

| Upstream | Phantom Tracks |
|---|---|
| `hle_os_save_context`, `hle_os_load_context` (NitroSDK thread switch) | `ntr_nitro_save_context` / `load_context` / `init_context` (`hooks.txt`, `engine/runtime/src/nitro.cpp`) |
| `hle_st_no_touch` (ov000 `02096ad4`): the stick's direction where a held stylus's would be | `st_stick.cpp`, `st_pad.cpp` (`st_pad_field`, `st_pad_call_move`): the native D-pad and stick controls |
| `assist_st.c` slash, spin, roll (scripted pen strokes) | `st_pad.cpp` (roll, B + Y, the action button), `st_actions.cpp` |
| `assist_st.c` train: gear notches, the rail switch, the whistle | `st_train.cpp` (gears with the reverse detent, the queued switch, the whistle, the view), `touch_zones.cpp` |
| `assist_st.c` Spirit Flute (`assist_st_flute`) | the flute and duet hooks (`st_flute_update`, `st_flute_screen`, `st_duet_update`, `st_duet_judge`), Auto Duet |
| `find_choices` (answers to a question) | `choice_select.hpp` with `st_text.cpp` |
| `find_targets`, `item_row`, `step_focus` (menu focus from drawn pixels) | `menu_select.hpp` / `shop_select.hpp` with `st_menus.hpp`, from the OAM. The bars' sprites are still to be measured (see below) |
| `item_frame`, `assist_st_aim` (item aiming) | `item_aim.cpp`, `st_aim.cpp` |
| the scene log (`ST_SCENELOG`) | `st_dev_warp_request` and the debug overlay's "last change asked" line (`st_dev.cpp`, `--dev`) |

## Deferred (not in this change)

| Upstream | What it does | Why not now | Phase |
|---|---|---|---|
| the map view's exit (`g_st_map_exit_req`, `UnkStruct_0204a088` at `0204a068`) | leaves the map the way its own exit does | belongs with one-screen presentation | 4 |
| `hle_st_zelda_step` (ov093 `0216b040`; rev 1 `0216b1c0`), `zelda_frame` | Phantom Zelda walked with the stick instead of a drawn path | done: `games/st/frontend/src/st_zelda.cpp` ("Phantom Zelda": Drawn path (DS), the default, or Free move; the Zelda key; hooks on `func_ov093_0216b060` before and after, `func_ov093_0216b60c` and `func_ov093_021691e0` in all three releases), the USA release's only until her path record is checked live in Europe; not ported: the action prompt's "Ride", `st_cam_chain` | 5 |
| `st_choose_target`, `st_actor_verb`, `st_obj_verb`, `assist_st_prompt` (`SV_*` verbs) | the Action prompt: what the action button would do here (Speak, Read, Grab...) | done: `games/st/frontend/src/st_prompt.cpp` (Speak, Read, Lift, Open, Check, Stamp, Grab, Throw; all three releases; the Phantom Zelda, train and rabbit-net prompts are not ported, nor `st_cam_chain`) | 5 |
| `train_target` (actor manager `027E0CE4`) | the cannon aims at the nearest enemy | gameplay assist; vehicle controls already aim with the pointer | 5 |
| `rail_route`, `rail_train` | draws the route on the rail map from a chosen stop | assist; needs the map's graph read live | 5 |
| `blk_frame`, `blk_arrows` | pushing blocks with the stick | assist; depends on the touch screen's arrows | 5 |
| `name_targets`, `name_type` | typing on the name keyboard from a real keyboard | assist | 5 |
| `hle_st_msg_char` (ov000 `020686b8`) | text speed: more than one character a step | enhancement, off by default when it comes | 5 |
| `hle_st_bmg_entry` (ov000 `02067548`) for redrawing remarks | which message the game looked up (Zelda's train remarks drawn again) | belongs with the top-screen remarks overlay; the hook itself is now in (Button names in text, above) | 4 |
| `hle_st_seq_start`, `hle_st_player_volume`, `hle_st_strm_volume` (main `020032c8`, `0202a34c`, `020067b4`) | separate Music and Sound effects volumes | a new setting for both games and both devices | 5 |
| `hle_os_create_thread` (main `02026ba4`) | a thread made again on an ended one's record starts fresh | their runtime's thread model; ours (fibers, `nitro.cpp`) has shown no such fault | none unless a bug shows it |

## Still to measure: ST's Menu, Items and Shop bars

`st_menus.hpp` ships with no panels (a screen with no matching bar gets no selector), because the bars' OAM palette
and rectangles cannot be taken from the decomp and upstream finds them by pixel colour, not by OAM. To fill them in,
run a build with pad debug on (a `pad-debug.txt` file in the game's data folder), open the Menu bar, the Items row and a shop, and copy the `menu:` lines from the log
(each lists the touch screen's sprites: palette, x, y, w, h). About a minute per screen.
