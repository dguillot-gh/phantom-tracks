#!/usr/bin/env python3
"""Renders our own drawings (drawings.py) into the sheets "HD text and menus" shows: engine/frontend/res/hd_art_<game>.png
and .txt (frontend/src/hd_art.cpp reads them). Needs Pillow and a Chromium browser for the SVG.
  python build.py [--browser <path to msedge or chrome>] [--out <folder>]"""
import argparse
import importlib
import pathlib
import re
import subprocess
import tempfile

from PIL import Image

import drawings

HERE = pathlib.Path(__file__).resolve().parent
RES = HERE.parent.parent / "frontend" / "res"
UP, PAD, WIDTH = 8, 2, 720  # texels to a DS pixel; the border round a drawing and the sheet's width, in DS pixels
BROWSERS = (r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe", r"C:\Program Files\Google\Chrome\Application\chrome.exe", "chromium", "google-chrome")


def boards(game):
    out = {}
    for line in (HERE / f"pieces_{game}.txt").read_text().splitlines():
        if line.startswith("#") or not line.strip():
            continue
        v = line.split()
        if line.startswith(" "):
            out[name][2].append(v)
        else:
            name = v[0]
            out[name] = (int(v[1]), int(v[2]), [])
    return out


def mirrored(game):
    """Pieces the game only shows mirrored: name -> the drawing it is a part of, the part's x and y, mirrored in x and in y."""
    rows = (l.split() for l in (HERE / f"pieces_{game}.txt").read_text().splitlines() if l[:1] not in ("", " ", "#"))
    return {v[0]: v[3:] for v in rows if len(v) > 3}


def fits(game):
    """fit_<game>.txt: what brings a drawing onto the place the game's own picture has in its cell (name, scale x y, move x y)."""
    return {v[0]: v[1:] for v in (l.split() for l in (HERE / f"fit_{game}.txt").read_text().splitlines()) if v and v[0] != "#"}


MAP_PIECE = 16  # a map's picture this large, in DS pixels, is known for sure; smaller pieces may be on other screens too
NOT_ONLY_MAPS = {"key", "tear_small"}


def own(game):
    """own_<game>.txt: the pictures that stay the game's own. They are on the sheet, but not in the list of pieces: it has
    their larger pieces as "map" lines instead, by which the renderer knows a screen with a map."""
    return {n for l in (HERE / f"own_{game}.txt").read_text().splitlines() if l[:1] != "#" for n in l.split()}


def cut(svg):
    """Shapes marked data-cut take away what is under them: a mask over all that was drawn before them."""
    n = 0
    while (m := re.search(r'<(rect|path)([^>]*) data-cut="1"/>', svg)):
        n += 1
        # (inside its own group when it has one: up to the last <g ...> that is still open)
        start, depth = 0, 0
        for t in reversed(list(re.finditer(r"<g[ >]|</g>", svg[: m.start()]))):
            depth += 1 if t.group() == "</g>" else -1
            if depth < 0:
                start = svg.index(">", t.start()) + 1
                break
        mask = f'<mask id="cut{n}-ID" maskUnits="userSpaceOnUse" x="-50" y="-50" width="200" height="200"><rect x="-50" y="-50" width="200" height="200" fill="#fff"/><{m[1]}{m[2]}/></mask>'
        svg = svg[:start] + mask + f'<g mask="url(#cut{n}-ID)">' + svg[start : m.start()] + "</g>" + svg[m.end() :]
    return svg


def build(game, browser, out, fit=True):
    art, bs, moves = getattr(drawings, game)(), boards(game), fits(game) if fit else {}
    try:  # (items_<game>.py: the second pass of the items, drawn on their places already)
        items = getattr(importlib.import_module(f"items_{game}"), game)()
    except ModuleNotFoundError:
        items = {}
    art.update(items)
    moves = {n: m for n, m in moves.items() if n not in items}
    for name, (of, px, py, fx, fy) in mirrored(game).items():
        w, h, _ = bs[name]
        art[name] = art.get(name) or f'<g transform="translate({w * int(fx)} {h * int(fy)}) scale({1 - 2 * int(fx)} {1 - 2 * int(fy)}) translate({-int(px)} {-int(py)})">{art[of]}</g>'
    missing = sorted(set(bs) - set(art))
    if missing:
        print(f"{game}: not drawn: {', '.join(missing)}")
    stay = own(game)
    if unknown := sorted(stay - set(bs)):
        print(f"{game}: in own_{game}.txt, but no such drawing: {', '.join(unknown)}")
    x = y = row = 0
    page, lines = [], [f"up {UP}"]
    for i, (name, (w, h, pieces)) in enumerate(sorted(bs.items(), key=lambda b: -b[1][1])):
        if name not in art:
            continue
        if x + w + 2 * PAD > WIDTH:
            x, y, row = 0, y + row, 0
        svg = cut(art[name]).replace("-ID", f"-{i}")
        if name in moves:
            sx, sy, mx, my = moves[name]
            svg = f'<g transform="translate({mx} {my}) scale({sx} {sy})">{svg}</g>'
        svg = re.sub(r'id="(\w+)"', rf'id="\1-{i}"', svg)
        svg = re.sub(r"url\(#(\w+)\)", rf"url(#\1-{i})", svg)
        page.append(f'<svg style="left:{x * UP}px;top:{y * UP}px" width="{(w + 2 * PAD) * UP}" height="{(h + 2 * PAD) * UP}" '
                    f'viewBox="{-PAD} {-PAD} {w + 2 * PAD} {h + 2 * PAD}">{svg}</svg>')
        if name not in stay:
            lines.append(f"# {name}")
            for px, py, pw, ph, pid, *mean in pieces:
                lines.append(f"{pid} {pw} {ph} {(x + PAD + int(px)) * UP} {(y + PAD + int(py)) * UP} {' '.join(mean)}")
        x, row = x + w + 2 * PAD, max(row, h + 2 * PAD)
    lines += ["# on maps only", *dict.fromkeys(
        f"map {p[4]} {p[2]} {p[3]} {' '.join(p[5:8])}" for name in sorted(stay - NOT_ONLY_MAPS) if name in bs
        for p in bs[name][2] if min(int(p[2]), int(p[3])) >= MAP_PIECE)]
    size = (WIDTH * UP, (y + row) * UP)
    fonts = "".join(f"@font-face{{font-family:{n};src:url('{(RES / 'fonts' / f).as_uri()}')}}" for n, f in (("Rock", "RocknRollOne-Regular.ttf"),))
    html = f"<!doctype html><style>{fonts}body{{margin:0}}svg{{position:absolute;overflow:hidden}}</style>{''.join(page)}"
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "a.html").write_text(html, encoding="utf-8")
        subprocess.run([browser, "--headless=new", "--disable-gpu", f"--user-data-dir={tmp / 'profile'}", "--allow-file-access-from-files", "--hide-scrollbars",
                        "--force-device-scale-factor=1", "--default-background-color=00000000", f"--window-size={size[0]},{size[1]}", "--virtual-time-budget=4000",
                        f"--screenshot={tmp / 'a.png'}", (tmp / "a.html").as_uri()], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=180)
        img = Image.open(tmp / "a.png").convert("RGBA").crop((0, 0, *size))
    # (colours rounded to steps of 4, which no eye sees: a quarter smaller)
    img = Image.merge("RGBA", [c.point([255 if v == 255 else min(252, (v + 2) // 4 * 4) for v in range(256)]) for c in img.split()])
    img.save(out / f"hd_art_{game}.png", optimize=True)
    (out / f"hd_art_{game}.txt").write_text("\n".join(lines) + "\n", newline="\n")
    print(game, size, (out / f"hd_art_{game}.png").stat().st_size // 1024, "KB,", sum(not l.startswith(("#", "up")) for l in lines), "pieces")


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("--browser", default=next((b for b in BROWSERS if pathlib.Path(b).exists()), BROWSERS[-1]))
    a.add_argument("--out", type=pathlib.Path, default=RES)
    a = a.parse_args()
    for g in ("ph", "st"):
        build(g, a.browser, a.out)
