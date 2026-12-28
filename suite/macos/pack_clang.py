#!/usr/bin/env python3
"""Collects the clang and lld the Mac app compiles a player's game with into one folder that runs from anywhere.

  pack_clang.py <out folder> [<llvm prefix> <lld prefix>]     (default: Homebrew's llvm and lld)

Copies both programs and every library they load that macOS does not have itself, points them at each other
(@loader_path), and signs them again (ad hoc), which every changed file needs.
"""
import pathlib
import re
import shutil
import subprocess
import sys


def out(*cmd):
    return subprocess.run([str(c) for c in cmd], check=True, capture_output=True, text=True).stdout


def libraries(path):
    """The library names `path` loads (its own name, which a library lists first, left out)."""
    names = [m.group(1) for m in re.finditer(r"^\s+(\S.*?) \(compatibility", out("otool", "-L", path), re.M)]
    own = out("otool", "-D", path).splitlines()[1:]
    return [n for n in names if n not in own]


def main():
    dest = pathlib.Path(sys.argv[1])
    prefixes = [pathlib.Path(p) for p in sys.argv[2:4]] or [
        pathlib.Path(out("brew", "--prefix", p).strip()) for p in ("llvm", "lld")]
    llvm, lld = prefixes
    shutil.rmtree(dest, ignore_errors=True)
    dest.mkdir(parents=True)
    search = [llvm / "lib", lld / "lib"]

    def find(name, user):
        if name.startswith("@"):
            base = name.split("/", 1)[1]
            for folder in [user.parent, user.parent.parent / "lib", *search]:
                if (folder / base).exists():
                    return (folder / base).resolve()
            raise SystemExit(f"{user} loads {name}, which is nowhere to be found")
        return pathlib.Path(name).resolve()

    todo = [((llvm / "bin" / "clang").resolve(), "clang"), ((lld / "bin" / "lld").resolve(), "lld")]
    done = {}
    while todo:
        src, name = todo.pop()
        if name in done:
            continue
        done[name] = src
        target = dest / name
        shutil.copy(src, target)
        target.chmod(0o755)
        changes = []
        for lib in libraries(src):
            if lib.startswith(("/usr/lib/", "/System/")):
                continue
            base = lib.rsplit("/", 1)[1]
            changes += ["-change", lib, f"@loader_path/{base}"]
            todo.append((find(lib, src), base))
        subprocess.run(["strip", "-x", str(target)], check=False, capture_output=True)
        if name.endswith(".dylib"):
            changes += ["-id", f"@loader_path/{name}"]
        if changes:
            out("install_name_tool", *changes, target)
        out("codesign", "--force", "--sign", "-", target)

    for prefix, tool in ((llvm, "llvm"), (lld, "lld")):
        licence = next((p for p in (prefix / "LICENSE.TXT", prefix / "LICENSE") if p.exists()), None)
        if licence:
            shutil.copy(licence, dest / f"LICENSE-{tool}.txt")
    # What the object cache knows this compiler by (mac_optimizer.cpp)
    (dest / "version.txt").write_text(out(dest / "clang", "--version").splitlines()[0] + "\n" +
                                      out(dest / "lld", "-flavor", "darwin", "--version").strip() + "\n")
    print((dest / "version.txt").read_text())
    for f in sorted(dest.iterdir()):
        print(f"{f.stat().st_size / 1e6:8.1f} MB  {f.name}")


if __name__ == "__main__":
    main()
