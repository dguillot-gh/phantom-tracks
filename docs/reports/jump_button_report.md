# Jump Button Report (Phantom Hourglass & Spirit Tracks)

Status: **Report only — no jump button implemented.** The inspected symbol tables confirm vertical velocity and gravity hooks exist in Phantom Hourglass, while Spirit Tracks lacks equivalent named symbols in `functions.txt`. A safe flat-ground jump cannot be implemented without verifying live collision, ledge-hop state transitions, and pit/door/room-edge safety in game.

## Findings from the Local Repository

### Phantom Hourglass (`games/ph/frontend/config/azee/functions.txt`)

Inspected symbols:
- `020bc1c8 54 a _ZN14PlayerLinkBase11SetVelocityEP5Vec3pb` (`PlayerLinkBase::SetVelocity(Vec3p*, bool)`)
- `020c3010 24 a _ZN5Actor12ApplyGravityEv` (`Actor::ApplyGravity()`)
- `020bb4e4 50 a _ZN14PlayerLinkBase15ChangeLinkStateEi` (`PlayerLinkBase::ChangeLinkState(int)`)
- `020bb534 5c a _ZN14PlayerLinkBase15SetLinkSubStateEii` (`PlayerLinkBase::SetLinkSubState(int, int)`)

Related state context in `games/ph/frontend/src/ph_prompt.hpp`:
- `kPlayerPos` (`0x027E0F94`): `gPlayerPos` (`x, y, z`, Q12)
- `kLinkState` (`0x027E0FD0`) / `kLinkStates` (`0x027E0FDC`): `0` move, `1` item, `2` interact, `3` follow, `4` roll, `5` hurt, `6` scene.
- `ph::prompt::on_post` (`ph_prompt.cpp`): checks `link_state == 3 && peek(peek(kLinkState) + 4) == 10` for standing on a post.

What is **not** proven from the repo alone (needs measuring in decomp/game):
- Exact ledge-hop state/substate IDs and whether the ledge-hop routine can be entered cleanly on flat ground.
- Exact ground-return check and vertical velocity damping inside `Actor::ApplyGravity()`.
- Whether a mid-air hop over gaps, pits, water, doors, room edges, or enemies bypasses trigger volumes or skips landing/fall recovery.

### Spirit Tracks (`games/st/frontend/config/bkie/functions.txt`)

Inspected symbols:
- Searches for `Gravity`, `Velocity`, `Jump`, `Ledge`, and `PlayerLink.*Fall` returned **no matching named symbols** in `games/st/frontend/config/bkie/functions.txt`.
- Player actor base symbols exist (`PlayerLinkActor`, `PlayerActorBase_70`, `PlayerLinkActor_9C`, `PlayerLinkActor_A4`), and `st_prompt.cpp` reads Link's position from `data_027e0ce0 -> +0x40 -> +0x32C` (`+0` x, `+4` y, `+8` z, Q12).

What is **not** proven from the repo alone (needs measuring in decomp/game):
- Exact vertical velocity offset, gravity function, ledge-hop state machine, and ground-return condition.

## Softlock Safety Analysis

1. **Physical hop (changing world `y` / vertical velocity):**
   - **Risk:** High until verified. Altering Link's `y` or vertical velocity mid-frame could let him clear low collision barriers, skip pit/water fall triggers, miss door/room-edge loading zones, or land outside valid floor polygons.
   - **Verdict:** Do **not** ship a physical jump until PH's `PlayerLinkBase::SetVelocity` / `Actor::ApplyGravity` and ST's unnamed equivalents are traced against floor collision and gap triggers.

2. **Visual-only hop (lifting the drawn model only):**
   - **Risk:** Zero softlock risk because collision and gameplay coordinates stay grounded.
   - **Limitation:** Purely cosmetic; does not jump over low hazards or gaps and would not satisfy players expecting real jump physics.

## Recommendation

Keep this branch as **report only**. If a jump button is pursued later:
1. Trace `PlayerLinkBase::SetVelocity` (`0x020bc1c8`) and `Actor::ApplyGravity` (`0x020c3010`) in PH (and locate the ST equivalents) to confirm the exact ledge-hop state IDs and ground-contact flags.
2. Restrict any future physical hop to flat, grounded `move` state (`link_state == 0`), clamp apex to ~0.5x ledge-hop height, and disallow triggering near room edges, doors, pits, water, or while carrying/aiming.
3. Expose the binding **unbound by default** in Controls.

## Needs Measuring

- **PH:** Ledge-hop state/substate IDs, flat-ground entry preconditions, vertical velocity field offset in `Actor` / `PlayerLinkBase`, and pit/door/water trigger height checks.
- **ST:** Unnamed gravity, vertical velocity, ledge-hop state transition, and ground-contact functions corresponding to PH's `Actor::ApplyGravity` and `PlayerLinkBase::SetVelocity`.
