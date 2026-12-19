# Phase 0 hand-off: combined test branch

## Done (2026-12-19, finished on the owner's PC)

Phase 0 is finished. Phase 1 can start.

- **Plan branch:** `docs/wide-arm9-plan` is pushed, with draft PR #288 to `main`.
- **Combined branch:** `test/preview` (#278) now holds the combined branch, `4c255f7b`. It fast-forwarded from
  `48e6f8d9`, so the old history is kept. #278's body has the full table.
- **CI on `4c255f7b`:** all green (Windows, Linux, Android and every tooling job).
- **Local builds on Windows:** suite 23/23, PH 46/47, ST 41/42. The one failure in each game is `build_scripts`,
  which needs nmake; that PC has none.
- **Manifest:** `menu_manifest.txt` was regenerated with `test_menu --write`, with no change.
- **Fixed on the combined branch (step 5 review):**
  - #255's game pause pressed Start for the game when the port menu opened or closed. #283's Adventure menu Start
    check took that Start, so with the Adventure menu on, the port menu opened the Adventure menu and the game never
    paused. Now the Adventure menu doesn't open while the pause step presses, and the game isn't paused while the
    Adventure menu is open. Whichever of #255 and #283 merges second needs the same change. Not tried in play.
  - #279's Spanish wording is now "(solo un poco en los templos)".
- **Authorship:**
  - The cloud session's own commits (the 2 plan commits and the 14 merge commits) were re-authored to the owner
    with the Claude trailers dropped. The code is unchanged, and PR commits were left alone.
  - #285, #286 and #287 had work-email commits, which the pre-push hook refuses. They were re-authored on their own
    branches at the owner's request: same code, personal email.
- **Left out, as before:**
  - #245 needs a rebase on #274's HD text draw loop.
  - #232 needs re-cutting without its clock (#270 replaces it).
  - #229 is replaced and can be closed.

### Decisions the owner still owes
- Close #229.
- Ask #245's author for the rebase.
- Re-cut #232 (the owner's).

### First steps for Phase 1
Start a new session from `docs/wide-arm9-plan` with the kit's Phase 1 prompt. The owner's PC has both games, so
that session can run the scripted checks that the plan lists as "written but unrun".

## What the cloud session left (original hand-off, kept below)

State on 2026-12-19. **Built locally only: nothing is pushed.** GitHub refuses pushes from this account
("Claude doesn't have GitHub access to dguillot-gh/phantom-tracks for your organization", 403), so `test/preview`
(#278) on GitHub is unchanged and no CI has run on the result.

## What was built

Local branch `preview-local`: the existing `test/preview` (#278), with `main` (`bdc0bbb`) merged in (clean), then
every open PR's current head merged on top.

| PR | Result |
|---|---|
| #231, #233, #234, #235, #236, #262, #266, #269, #272 | already in #278 at their current heads |
| #253, #255, #270, #281, #285, #286 | merged clean |
| #274 | conflict in `suite/tests/CMakeLists.txt`: kept the combined branch's side (it also has #269's `test_start_hold`) |
| #275 | conflict in `NOTICE.md`: kept the combined branch's side (it already had #275's line) |
| #267 | conflict in `NtrGameActivity.java`: kept both (Start hold and clock, then the Spanish setting) |
| #287 | conflict in `menu_model.hpp`: row list keeps `kRowClock` and gains `kRowAutoBlow` |
| #279 | conflict in `menu_model.cpp`: #267's translated Free camera row, with #279's "(a little in temples)" added to both languages (the Spanish wording is new: "un poco en los templos") |
| #284 | conflict in `achievements.cpp`: #267's `title_of` / `description_of`, plus #284's `t.number` |
| #283 | conflicts in `menu_model.cpp`, `menu_model.hpp`, `MenuRows.java`, `docs/CONTROLS.md`, `games/ph/frontend/CMakeLists.txt`, `games/ph/frontend/src/main.cpp`: both sides kept everywhere. The Adventure menu row is English only (not through `tr`). In `main.cpp` the game-pause step (#255) runs before the Adventure menu's Start check: whether they agree in play is untested |
| **#245** | **left out.** Conflicts with #274 in `gl_present.cpp`, `hd_text.hpp`, `ph_text.cpp`, `ph_text.hpp`: both rewrite the HD text draw loop and `set_hd_text_enabled`. Needs its author to rebase on #274 |
| **#232** | **left out.** Its mouse clamp, TouchTurns and clock are one commit across 21 files, conflicting in 16 with #270's clock. Needs re-cutting without the clock |
| #229 | left out as planned (replaced by merged #268 plus #274) |

Against `main`, as separate PRs: 11 merge clean (#253, #255, #236, #274, #275, #279, #281, #284, #285, #286, #287)
and 13 conflict (#231, #232, #233, #234, #235, #245, #262, #266, #267, #269, #270, #272, #283), mostly in `NOTICE.md`,
`menu_model.*`, `MenuRows.java`, `runtime_internal.hpp` and PH's `main.cpp`. Several of those conflicts come from
each PR appending to the same place, so they clear as the PRs merge one by one in the plan's order.

## Not verified

- No build and no CI. Only `menu_model.cpp` was syntax-checked.
- `engine/tests/menu_manifest.txt` was merged as text, not regenerated with `test_menu --write`.
- Nothing was played.

## Next steps

1. Once pushing works: push the plan branch, then push `preview-local` over `test/preview` (a force push: its
   history was kept, so `--force-with-lease` is only needed if GitHub's copy moved), and update #278's body from the
   table above. If the container was replaced, redo the merges from this table; it took one pass.
2. Fix what CI finds, regenerate the manifest, and check `MenuRowsTest`.
3. Then Phase 1 (`docs/wide-arm9/PLAN.md`).

Later phases depend on: #272 (`fiber.cpp`), #255 and #270 (`runtime.cpp`), #262 (`layout.hpp`), #233
(`pointer.hpp`), #234 (PH hooks) and #245 (`single_draw.hpp`, `single_screen.hpp`) merging to `main` first, or the
phase's PRs will conflict with them.
