# Over-the-Shoulder Bow Camera Report

Recommendation: **Not worth it right now.** Both games are built around a fixed top-down DS camera and flat horizontal projection assumptions; lowering the camera behind Link's shoulder carries major indoor culling, geometry pop-out, and aiming-mismatch risks.

## 1. Can `free_camera` Drop Low Behind Link's Shoulder?

No — by design, `engine/frontend/src/free_camera.hpp` restricts the orbit angle specifically to protect DS-built geometry:

- **Minimum elevation:** `lo = max(th0 - 13 deg, min(th0, 28 deg))` (`free_camera.hpp:100`). It cannot drop anywhere near eye/shoulder level (`0–10 deg`).
- **Indoor limits:** Both `ph_freecam.hpp` and `st_freecam.hpp` clamp indoor/dungeon areas to `±45 deg` yaw and `h_lo = 0.0f` (never lower than the DS camera's default height).
- **Reason documented in source:** Dungeons, boss rooms, houses, and train cars are built for the DS's viewing angle only; lowering or turning past ~45 degrees exposes the void past room edges and missing back-faces.

## 2. Culling, Missing Ceilings, and Geometry Pop-Out Risks

- Because `ph_freecam` and `st_freecam` orbit the camera position (`+0x260` in PH, `+0x34` in ST) and rebuild the view matrix, the games' own frustum culling follows the camera.
- Rooms have **no ceilings** and minimal/single-sided upper walls outside the top-down view cone.
- Dropping behind Link's shoulder looks straight across rooms instead of down at the floor, exposing:
  - Missing room ceilings and open sky/void behind dungeon walls.
  - Back-face culled wall interiors and unloaded props beyond the room's original camera frustum.
  - Wall-clipping between the camera and Link when backing against a room wall (neither game has a spring-arm camera wall-collision solver in `free_camera.hpp`).

## 3. Arrow Flight Physics (Flat vs. Pitch)

- Inspected `functions.txt` symbols:
  - **PH (`azee`):** `ActorArrow` (`0x0211fcd0`–`0x02120e64`, overlay 14), including `ActorArrow::Init`, `ActorArrow::CollidesWith`, `ActorArrow::vfunc_14`, and `ActorArrow::vfunc_20`.
  - **ST (`bkie`):** `ActorShotArrow` (`0x020f13fc`–`0x020f1c24`, overlay 31), including `ActorShotArrow::Init`, `ActorShotArrow::SetState`, and `ActorShotArrow::Update`.
- **Unverified (needs measuring):** Whether either `ActorArrow` or `ActorShotArrow` supports vertical pitch or flies strictly along a flat horizontal plane. Neither game's existing aiming adapter (`ph_aim.cpp`, `st_aim.cpp`) passes pitch — both send a 2D touch-screen point (`Radial` profile).
- If arrows fly strictly flat, an over-the-shoulder view would visually mislead players into aiming upward/downward at targets that arrows cannot actually hit along a pitched ray.

## 4. Recommendation

**Do not build an over-the-shoulder bow camera.** The current top-down/tilted `free_camera` limits exist precisely because DS rooms lack ceilings, back-faces, and spring-arm collision. The **Targets** mode (`feat/item-targets`) solves bow aiming directly inside the games' actual camera framing with zero geometry pop-out risk.

## Needs Measuring

- **PH:** Exact velocity vector components in `ActorArrow::vfunc_14` / `ActorArrow::vfunc_20` (confirm whether `vy` is always 0 or follows slope/pitch).
- **ST:** Exact velocity vector components in `ActorShotArrow::Update` (`0x020f193c`).
