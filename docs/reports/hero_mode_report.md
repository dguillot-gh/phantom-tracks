# Hero Mode Report (Phantom Hourglass & Spirit Tracks)

Research report for an optional Hero Mode (double damage to Link, no recovery-heart world drops). **Step 1 only: no runtime or game code changes yet.** All addresses below come directly from `games/ph/frontend/config/{azee,azep}/functions.txt`, `games/st/frontend/config/{bkie,bkip,bkip1}/functions.txt`, and the existing frontend headers; anything that requires inspecting recompiled C or live RAM is listed under **Needs measuring**.

## 1. Every Way Link Loses Hearts

### Phantom Hourglass (`azee` USA / `azep` Europe)

Verified RAM (`games/ph/frontend/src/achievements.cpp`, `ph_adventure.hpp`, DTCM pointers shared by USA and Europe):

- `gPlayerManager` (`0x027E0FBC`): `+0x00` `mMaxHealth` (`u16`, quarter-hearts: 12 = 3 hearts, 64 = 16 hearts), `+0x02` `mHealth` (`u16`), `+0x06` `mShipHealth` (`s16`), `+0x08` `mSalvageArmHealth` (`u16`, max 5).
- `gPlayerLink` (`0x027E0F90`): `+0x0A` `kLinkHealth` (Link's current quarter-hearts).
- `gGameModeId` (`0x027E0618`): `2` = Adventure.

Verified health and damage functions in `functions.txt`:

| Function | Module | `azee` (USA) | `azep` (EUR) | Role |
| --- | --- | --- | --- | --- |
| `PlayerBase::SetHealth(short)` | `ov000` | `0x020a7cd4` | `0x020a7d34` | Absolute health write (init/load/reset) |
| `PlayerBase::AddHealth(short)` | `ov000` | `0x020a7d2c` | `0x020a7d8c` | Signed health delta (`r1` = `short` quarters) |
| `LinkStateBase::AddHealth(short)` | `ov000` | `0x020a81ac` | `0x020a820c` | State-level wrapper around health delta |
| `PlayerLinkBase::AddHealth(short, int)` | `ov000` | `0x020bc434` | `0x020bc494` | LinkBase health delta wrapper |
| `PlayerLink::AddHealth(short)` | `ov014` | `0x0213f538` | `0x0213f5dc` | PlayerLink health delta wrapper |
| `LinkStateDamage::OnStateEnter()` | `ov000` | `0x020ac160` | `0x020ac1c0` | Enters hit/damage state |
| `LinkStateDamage::vfunc_1c()` | `ov005` | `0x0210ebbc` | `0x0210ec3c` | Per-tick damage state update |
| `PlayerManager::IncreaseMaxHealth(short)` | `ov000` | `0x020b7fec` | `0x020b804c` | Heart Container max-health increase |
| `PlayerManager::UpdateShipMaxHealth()` | `ov000` | `0x020b8000` | `0x020b8060` | Ship max hearts update |

- **Single choke point?** `PlayerBase::AddHealth(short)` is the strongest candidate for Link's health changes, with `LinkStateBase::AddHealth`, `PlayerLinkBase::AddHealth`, and `PlayerLink::AddHealth` likely forwarding into it. Because its argument is a signed `short`, it almost certainly serves **both** damage (`r1 < 0`) and healing (`r1 > 0`).
- **Per-source routing (enemies, falls, lava, own `ActorBomb`/`ActorBlast`, bosses, TotOK cursed floor at 0 sand, story scenes):** The repository does not store recompiled C bodies, so whether every source routes through `PlayerBase::AddHealth(short)` or whether any hazard writes `mHealth` directly via `SetHealth` or struct store must be confirmed in recompiled C (**Needs measuring**).
- **S.S. Linebeck (ship hearts):** Ship health sits in `PlayerManager` at `+0x06` (`mShipHealth`, `s16`), separate from Link's `mHealth` (`+0x02`). No `AddShipHealth` / `DamageShip` symbol is named in `functions.txt` (**Needs measuring**).

### Spirit Tracks (`bkie` USA / `bkip`, `bkip1` Europe)

Verified RAM (`games/st/frontend/src/st_showcase.hpp`, `st_hooks.hpp`):

- `kPlayerStatePtr` (`0x027E0CE0`, `UnkStruct_027e0ce0`): `+0x00` `kPsHealth` (`u8`, quarter-hearts), `+0x01` `kPsHealthMax` (`u8`), `+0x34` `TrackState*` (`+0x24` `kTrainHeartsMax` `u32`, `+0x28` `kTrainHearts`), `+0x38` train state, `+0x40` land state.
- `functions.txt` has **no** named `AddHealth`, `SetHealth`, or `LinkStateDamage` functions across `bkie`, `bkip`, or `bkip1` (only `UICounter_Health` HUD code in `ov024`, `ActorUnkLAVA` in `ov084`, and unnamed `UnkStruct_027e0ce0` / `PlayerLinkActor_*` methods). All ST damage callers—including train hearts—must be traced by finding writers to `kPsHealth` and `kTrainHearts` (**Needs measuring**).

## 2. What Must Not Be Doubled, and How to Tell It Apart

- **Healing** (hearts, potions, fairy fountains, Heart Containers): passes a positive delta (`int16_t(r1) > 0`) or calls `PlayerManager::IncreaseMaxHealth`. A `before` hook on `PlayerBase::AddHealth(short)` that only doubles `r1` when `int16_t(c->r[1]) < 0` leaves all healing untouched.
- **Save loading, area init, and death/respawn resets:** use `PlayerBase::SetHealth(short)` or `SaveInventory` load rather than negative `AddHealth`. Gate the hook on Adventure mode (`gGameModeId == 2` in PH; `st::game_mode_playing() == 1` in ST) and never hook `SetHealth`.
- **Scripted story scenes / cutscenes:** check whether Link is in `LinkStateCutscene` (PH) or `PlayerDemo` (`st::addresses().player_demo[4]` in ST) before doubling (**Needs measuring** for PH's exact active-state field check).
- **Non-heart durability/timers:** PH's Salvage Arm (`kPmSalvageArmHealth`, `+0x08`, max 5) and Temple of the Ocean King sand timer (`kRelHourglassCurrent`) are separate fields and are unaffected by `AddHealth`.
- **Policy calls to confirm before Step 2:**
  - *TotOK cursed floor (sand = 0):* periodic drain while out of sand can kill rapidly if doubled; recommend keeping the per-tick curse drain at 1x unless explicitly wanted.
  - *Ship / Train hearts:* separate health fields (`kPmShipHealth` / `kTrainHearts`); easy to exclude in v1 and add once measured.

## 3. Damage That Kills at Once With Three Hearts

At starting health (**3 hearts = 12 quarter-hearts**), any base hit of **>= 6 quarter-hearts (1.5 hearts)** becomes **>= 12 quarter-hearts (3 hearts)** when doubled—an instant one-hit kill.

- **Provable from this repository:** None. Enemy, boss, trap, bomb, and vehicle damage tables live inside the game binaries / recompiled C, not in git (**Needs measuring**).
- **Can the story still be finished?** Yes, provided scripted story drains are excluded from doubling. Both games grant mandatory Heart Containers after dungeon bosses (PH scales from 12 to 64 quarter-hearts across 13 containers, verified in `achievements.cpp`), potions stay available, and combat/hazard hits are avoidable. Early-game mandatory encounters before the first Heart Container should still be checked for any >= 1.5-heart base hit once damage tables are measured.

## 4. Hearts Lying About (World Drops)

- **PH:** `ActorSpawner::Spawn(uint32_t id, Vec3p*, ActorSpawnOptions*, ActorRef*)` (`ov000`, `0x020c3fe8` AZEE / `0x020c4048` AZEP) and `ActorSpawner::CreateActor(uint32_t)` (`0x020c3fbc` / `0x020c401c`) are verified central spawn entry points. `ActorRupee::Create` (`ov014`, `0x0213adc4` / `0x0213ae68`) and `ActorRefill*` (`ov014`) are named, but the recovery-heart actor ID and enemy/pot/grass drop tables are unnamed (**Needs measuring**).
- **ST:** `ActorProfileHeart::Create` (`0x020eece0` BKIE / `0x020eed00` BKIP / `0x020eee20` BKIP1), `ActorHeart::Init(int)` (`0x020eeeb8` / `0x020eeed8` / `0x020eeff8`), `ActorProfileRupee::Create` (`0x020e8ca4` BKIE), `MapObjectPot_Base` (`ov000`), and `MapObjectGrass` (`ov031`) are named, while the central drop-roll function is unnamed (**Needs measuring**).
- **Replacement: nothing vs. rupee:** Returning early (spawning **nothing**) is recommended over substituting a rupee. It matches official Zelda Hero Mode, avoids inflating rupee totals from grass/pots, and avoids constructing valid rupee spawn parameters.
- **Keeping potions, Heart Containers, and NPC hearts:** Potions (`EquipPotion`, `ActorShopItemPotion`, `ActorProfileRedPotionDrop`), Heart Containers (`ActorShopItemHeartContainer`, boss containers, `IncreaseMaxHealth`), and NPC/fairy heals use distinct actors or direct positive `AddHealth` calls. Filtering strictly on the recovery-heart pickup actor ID (and verifying whether any scripted/NPC heart spawns share that ID—**Needs measuring**) preserves all of them.

## 5. Where the Choice Is Kept

`.sav` files (`<data-dir>/saves/<code_lower>.sav`) must remain 100% readable by a real DS and older builds, so **nothing is written into `.sav`**.

| Option | Save safety | UX | Implementation cost |
| --- | --- | --- | --- |
| **Plain setting in `settings.ini`** (`hero_mode=0\|1`, Game tab) | `.sav` untouched | Toggle anytime; player switches manually between saves | **Lowest.** Reuses existing PC + Android menu/settings pipeline (`menu_model`, `pad_input`, `android_bridge.cpp`, `MenuRows.java`, `GameMenu.java`, `menu_manifest.txt`, `settings.ini`). |
| **Sidecar file per save slot** (`<data-dir>/saves/hero_mode.ini`) | `.sav` untouched | Separate Normal vs. Hero Mode per slot | **Medium.** Needs active save-slot RAM address in both games plus erase/copy detection so deleted slots don't retain stale flags. |
| **Chosen at New Game (File Select hook)** | `.sav` untouched (needs sidecar) | Most authentic console flow | **Highest.** Needs File Select hooks across all 5 releases, custom PC + Android prompt UI, and sidecar persistence. |

**Recommendation:** Use a **plain `settings.ini` toggle (OFF by default)** for v1. It works identically on PC and Android with zero hook overhead when off and zero risk of stale slot metadata. Per-slot sidecar binding can be layered on later once active-slot RAM addresses are measured.

## 6. Achievements

PH's local offline achievements (`games/ph/frontend/src/achievements.cpp`, 67 trophies; ST has none yet) are already disabled on the dev sandbox save (`!s_.sandboxed.load()` in `games/ph/frontend/src/main.cpp`). Hero Mode makes the game strictly harder and never easier. Auditing all health-linked PH achievements in `achievements.cpp` (`#51 Heartthrob`, `Blaaz` no-heal, `Gleeok` no-damage, `Bellum 1` < 3 hearts below max, `Bellum 2` <= 6 ship hits, `Bellum 3` < 3 hearts damage, `Prince of Red Lions` no-hit streak) shows every single one remains achievable—no-hit or low-hit clears still qualify and Heart Containers remain intact. **Recommendation: keep achievements ON in Hero Mode** (still off on the sandbox save).

## 7. Advice and Smallest First Version

**Ship Phantom Hourglass first** (`azee` + `azep`), gated by a single plain `settings.ini` toggle (`hero_mode=0`, off by default, Game tab on PC and Android, Spanish label beside English, documented in `docs/CONTROLS.md`). With it off, every hook is an immediate no-op.

Smallest v1 change set (after measuring the PH items below):

1. `before` hook on `PlayerBase::AddHealth(short)` (`0x020a7d2c` AZEE / `0x020a7d8c` AZEP): when Hero Mode is on, Adventure mode is active, not in a cutscene, and `int16_t(c->r[1]) < 0`, double `c->r[1]`.
2. `instead` hook on `ActorSpawner::Spawn` (`0x020c3fe8` AZEE / `0x020c4048` AZEP): when Hero Mode is on and `c->r[1]` equals the measured recovery-heart actor ID (and not a preserved NPC/story spawn), return `1` (spawn nothing).
3. Follow-up PR for PH ship damage (`kPmShipHealth`), TotOK cursed-floor policy, and Spirit Tracks (`bkie`, `bkip`, `bkip1`) once ST's health-writer and drop-spawner addresses are measured.

## Needs Measuring

- **PH — `PlayerBase::AddHealth(short)` call graph (`ov000 0x020a7d2c` AZEE / `0x020a7d8c` AZEP):** Confirm in recompiled C whether `LinkStateBase::AddHealth`, `PlayerLinkBase::AddHealth`, `PlayerLink::AddHealth`, `LinkStateDamage::OnStateEnter`, falls, lava, `ActorBomb`/`ActorBlast`, bosses, TotOK cursed floor (0 sand), and story drains all call `PlayerBase::AddHealth(short)` with negative `r1` (so doubling happens once, not twice, and no hazard bypasses it via `SetHealth` or direct store to `gPlayerManager + 0x02`).
- **PH — Cutscene/story state guard:** Inspect `PlayerLink::GetLinkStateCutscene()` (`ov014 0x0213ee7c` AZEE) and `PlayerLinkBase::ChangeLinkState(int)` (`ov000 0x020bb4e4` AZEE) to verify how to detect an active cutscene state from `gPlayerLink` without guessing offsets.
- **PH — Ship damage writer:** Find all functions writing `gPlayerManager + 0x06` (`kPmShipHealth`); only `PlayerManager::UpdateShipMaxHealth()` (`0x020b8000` AZEE / `0x020b8060` AZEP) is named in `functions.txt`.
- **PH — Recovery-heart actor ID and drop callers:** Inspect callers of `ActorSpawner::Spawn` (`0x020c3fe8` AZEE / `0x020c4048` AZEP) and `ActorSpawner::CreateActor` (`0x020c3fbc` / `0x020c401c`) to identify the exact recovery-heart pickup `actor_id` and confirm enemies/pots/grass use it while NPC/story heals do not.
- **PH & ST — Base damage values >= 6 quarters (1.5 hearts):** Inspect enemy/boss/hazard damage values in recompiled C to list exact one-hit-kill attacks at 3 hearts (none are present in git).
- **ST — Link health and train health writers (`bkie`, `bkip`, `bkip1`):** Trace all writers to `*(0x027E0CE0) + 0x00` (`kPsHealth`) and `*(*(0x027E0CE0) + 0x34) + 0x28` (`kTrainHearts`) across `UnkStruct_027e0ce0` and `PlayerLinkActor_*` methods, then match Europe (`bkip`, `bkip1`) by code.
- **ST — Heart drop spawner (`bkie`, `bkip`, `bkip1`):** Inspect callers of `ActorProfileHeart::Create` (`0x020eece0` BKIE / `0x020eed00` BKIP / `0x020eee20` BKIP1), `ActorHeart::Init(int)`, `MapObjectPot_Base`, and `MapObjectGrass` to confirm whether hooking `ActorProfileHeart::Create` or the drop-table roller cleanly suppresses world hearts without affecting NPC/story hearts.
- **PH & ST — Active save slot index (only if per-slot sidecar is chosen later):** No active-slot RAM address is documented in `ph_adventure.hpp`, `achievements.cpp`, or `st_hooks.hpp`.
