#!/usr/bin/env python3
"""Auto hourglass (frontend/src/ph_sphere.hpp) in the real game: a regression check to run by hand.

    python sphere_ingame.py --exe PhantomHourglass.exe --rom your.nds --save your.sav STATE...

Each STATE is a save state taken in one of the last two fights with the Phantom Sphere ready (a slot-NN.state or a dev
state; game data: keep it local). It runs in the dev sandbox, in a throwaway folder, on copies: neither your save nor your
states are touched. For each state: LT, the player's own tap on the icon, LT while paused in between, the setting off, and
with Lock-on on a tap of LT (draws) and LT held (does not).
About a minute; the exit code is 0 if every check held.
"""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

LOAD, GO = 60, 140  # the frames the state is loaded and the button pressed
LT = f"{GO} stick 0,0,0,0,1 4"
TAP = f"{GO} touch 128,176 4"
ON = ["--auto-hourglass"]
LOCK = ON + ["--lock-on"]
CASES = {  # name: (settings on, script, is time to stop)
    "LT": (ON, [LT], True),
    "tap": (ON, [TAP], True),
    "pause": (ON, [LT, f"{GO + 25} press START 4", f"{GO + 90} touch 128,67 4",
                   f"{GO + 100} touch 128,96 4"], True),  # (Continue: higher in the temple, over Save and Quit)
    "off, LT": ([], [LT], False),
    "off, tap": ([], [TAP], False),
    "Lock-on, LT tapped": (LOCK, [LT], True),
    "Lock-on, LT held": (LOCK, [f"{GO} stick 0,0,0,0,1 90"], False),
}
END = GO + 330


def sandboxed(state: bytes) -> bytes:
    """The state marked as the sandbox's (savestate.cpp: version 3 has the marks after the header)."""
    version = struct.unpack_from("<I", state, 4)[0]
    if version >= 3:
        return state[:20] + struct.pack("<I", struct.unpack_from("<I", state, 20)[0] | 1) + state[24:]
    return state[:4] + struct.pack("<I", 3) + state[8:20] + struct.pack("<I", 1) + state[20:]


def run(args, folder: Path, state: Path, name: str):
    on, script, want = CASES[name]
    work = folder / re.sub(r"\W+", "-", f"{state.stem}-{name}")
    dev = work / "data" / "dev_states"
    dev.mkdir(parents=True)
    (work / "data" / "dev").mkdir()
    shutil.copy(args.save, work / "data" / "dev" / "base.sav")
    shutil.copy(args.save, work / "own.sav")
    (dev / "test.state").write_bytes(sandboxed(state.read_bytes()))
    (dev / "test.json").write_text('{"id": "test", "name": "test", "sandbox": true}')
    (work / "in.txt").write_text("\n".join(["5 sandbox on", f"{LOAD} devstate load", *script, f"{END} quit"]) + "\n")
    cmd = [args.exe, args.rom, "--data-dir", work / "data", "--save-file", work / "own.sav", "--input-script",
           work / "in.txt", "--no-launcher", "--dev", "--unpaced", "--scale", "1", "--pad-mode", "controller"]
    cmd += ["--module", args.module] if args.module else []
    cmd += on
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy")
    done = subprocess.run([str(c) for c in cmd], env=env, capture_output=True, text=True, errors="replace", timeout=90)
    log = done.stdout + done.stderr
    (work / "log.txt").write_text(log, encoding="utf-8")
    stops = [int(n) for n in re.findall(r"sphere: done, open 1, time stopped (\d+)", log) if int(n) > 0]
    problems = []
    if done.returncode:
        problems.append(f"exit code {done.returncode}")
    if "state: loaded" not in log:
        problems.append("the state was not loaded")
    if want and len(stops) != 1:
        problems.append(f"time stopped {len(stops)} times, not once")
    if not want and "sphere: " in log:
        problems.append("the stylus was used, and should not have been")
    if (work / "own.sav").read_bytes() != Path(args.save).read_bytes():
        problems.append("the player's save changed")
    return f"{state.stem}, {name}", problems


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe", "rom", "save"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--module", help="the game module, if it is not beside the exe")
    p.add_argument("--only", default="", help="only the cases with this in their name")
    p.add_argument("--keep", action="store_true", help="keep the runs' folder (logs)")
    p.add_argument("states", nargs="+", type=Path)
    args = p.parse_args()
    for name in ("exe", "rom", "save", "module"):
        if getattr(args, name):
            setattr(args, name, str(Path(getattr(args, name)).resolve()))
    folder = Path(tempfile.mkdtemp(prefix="sphere-"))
    with ThreadPoolExecutor(5) as pool:
        results = list(pool.map(lambda job: run(args, folder, *job), [(s, c) for s in args.states for c in CASES if args.only in c]))
    for name, problems in results:
        print("FAIL" if problems else "ok  ", name, "; ".join(problems))
    if args.keep:
        print("logs:", folder)
    else:
        shutil.rmtree(folder, ignore_errors=True)
    return 1 if any(problems for _, problems in results) else 0


if __name__ == "__main__":
    sys.exit(main())
