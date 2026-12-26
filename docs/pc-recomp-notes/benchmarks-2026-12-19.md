# Benchmarks: ours against PH-PC-Recomp v0.9.9 (Phantom Hourglass)

Measured 2026-12-19 on the owner's laptop (Intel Core Ultra 7 356H, Intel integrated graphics, plugged in, nothing
else running). Theirs: v0.9.9, commit `0128768`, built from source with GCC 16.2 and the flags of their release build.
Ours: the combined test branch `test/preview` at `4c255f7b`, clang, OpenGL renderer. Both used the owner's own BIOS
and ROM. No game data is in this repository.

## Gameplay, unpaced (frames per second, median of 3 runs, higher is better)

Both ports load the same dev save with the same taps (title, file, Start, Adventure) and are timed over frames 1,800
to 3,600 with Link standing in the scene; screenshots confirmed both were in the same place.

| Scene (dev save) | 4x ours | 4x theirs | 2x ours | 2x theirs |
|---|---|---|---|---|
| Dee Ess Island dock (19) | 414 | 270 | 471 | 282 |
| Temple of the Ocean King (13) | 474 | 270 | 511 | 272 |
| Ghost Ship (11) | 432 | 285 | 513 | 279 |
| Temple of Ice (18) | 476 | 283 | 460 | 267 |

Ours is 1.5 to 1.9 times faster. Two of our first runs came in low (161 and 308); the median leaves them out.

## Gameplay, paced at 60 fps, 4x (CPU, share of one core, lower is better)

| Scene | Ours | Theirs |
|---|---|---|
| Dock | 34% | 96% |
| Temple of the Ocean King | 33% | 100% |
| Ghost Ship | 32% | 75% |
| Temple of Ice | 36% | 89% |

About 12 points of theirs is on purpose: their pacing spins through the last 2 ms of each frame.

## Title and demo (unpaced fps; paced CPU)

| 3D | Ours | Theirs |
|---|---|---|
| Native (ours software, theirs 1x on the processor) | 377 | 284 |
| 2x | 401 | 166 |
| 4x | 250 | 114 |
| Paced 60 fps, 2x / 4x | 39% / 37% | 114% / 118% |

## Why theirs is slower

Their own log at 4x on the title: 9.7 ms a frame, of which 4.0 ms is reading the HD 3D picture back from the
graphics card. Their 2D is composed on the processor, so the 3D has to come back every frame; they level off at
270-285 fps in play whatever the scene. At native resolution nothing comes back and they are close to us.

## Limits

Not measured: sailing, fights and busy rooms, phones (their code is x86-64 and desktop OpenGL only). One laptop with
integrated graphics. Ours shows both screens, theirs one screen in a 1280x720 window. Each port with its own
compiler. Bench-only changes in both (unpaced without vsync, the same timing line) are not committed anywhere.
