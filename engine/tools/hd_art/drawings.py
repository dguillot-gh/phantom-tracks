"""Our own drawings of the 2D sprites, as SVG in DS pixels: drawn here from simple shapes, none of the games' pictures."""
import math
import random

HEART = "M.5,1C.32,.82 0,.62 0,.29C0,.1 .13,0 .27,0C.38,0 .47,.06 .5,.17C.53,.06 .62,0 .73,0C.87,0 1,.1 1,.29C1,.62 .68,.82 .5,1Z"

BOLD = .8  # (RocknRoll One has one weight: the letters are thickened by this much)


def heart(x, y, w, h, fill, extra=""):
    return f'<path d="{HEART}" transform="translate({x} {y}) scale({w} {h})" fill="{fill}" {extra}/>'


def rect(x, y, w, h, fill, r=0, extra=""):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" {extra}/>'


def path(d, fill, extra=""):
    return f'<path d="{d}" fill="{fill}" {extra}/>'


def line(d, color, width, extra=""):
    return f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round" {extra}/>'


def circle(x, y, r, fill, extra=""):
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}" {extra}/>'


def text(s, x0, x1, base, size, fill="#fff", outline="#000", width=2.4, font="Rock", bold=None):
    """`s` from x0 to x1 on the line `base`, with a round outline."""
    bold = bold or (BOLD if (x1 - x0) / len(s) > 4.6 else .55)  # (narrow letters fill up sooner)
    a = f'x="{x0}" y="{base}" font-family="{font}" font-size="{size}" textLength="{x1 - x0}" lengthAdjust="spacingAndGlyphs"'
    return (f'<text {a} fill="{outline}" stroke="{outline}" stroke-width="{width + bold}" stroke-linejoin="round">{s}</text>'
            f'<text {a} fill="{fill}" stroke="{fill}" stroke-width="{bold}" stroke-linejoin="round">{s}</text>')


def digit(d, fill, outline, base, size):
    """A digit in its cell, 8 wide, its outline within it: nothing is left for the cell to cut off."""
    y = base - size * .43
    return f'<g transform="translate({4 - 4 * .82:.2f} {y - y * .87:.2f}) scale(.82 .87)">' + _digit(d, fill, outline, base, size) + "</g>"


def _digit(d, fill, outline, base, size):
    a = f'x="4" y="{base}" text-anchor="middle" font-family="Rock" font-size="{size * 1.04:.2f}"'
    # (the block: the middle of a 0, which the outline leaves open)
    return (rect(3, base - size * .56, 2, size * .4, outline) + f'<text {a} fill="{outline}" stroke="{outline}" stroke-width="{2.6 + BOLD}" stroke-linejoin="round">{d}</text>'
            f'<text {a} fill="{fill}" stroke="{fill}" stroke-width="{BOLD}" stroke-linejoin="round">{d}</text>')


def edge(width, y, seed, amp=0.45, step=2.6, start=0.0):
    """A torn edge from (start, y) to (start + width, y): the same height at both ends, so that boards go on in each other."""
    r = random.Random(seed)
    n = max(2, round(width / step))
    p = [(start + width * i / n, y + (0 if i in (0, n) else r.uniform(-amp, amp))) for i in range(n + 1)]
    d = f"L{p[0][0]:.2f},{p[0][1]:.2f}"
    for (ax, ay), (bx, by) in zip(p, p[1:]):
        m = (ax + bx) / 2
        d += f"C{m:.2f},{ay:.2f} {m:.2f},{by:.2f} {bx:.2f},{by:.2f}"
    return d


# ---- the paper bars of Phantom Hourglass, in three colourings: outline, edge, edge's shade, paper
GREEN = ("#123214", "#0c9010", "#6cbc34", "#c8e070")
ORANGE = ("#541404", "#e07404", "#f8a824", "#f8e05c")
GREY = ("#343438", "#746c74", "#a8a0a8", "#d8d8d8")


def paper(w, c, right=None, seed=1, nick=None, y0=2, y1=32, flat=False):
    """A strip of paper from the left side to `right` (None: through), y0 its top."""
    out, dark, mid, light = c
    e = w if right is None else right
    s = rect(-4, y0, w + 8, y1 - y0 + 4, out) + rect(-4, y0 + 1, w + 8, y1 - y0 + 4, dark)
    for inset, color, k in ((0, mid, 0), (0.9, light, 1)):
        x = e + 4 if right is None else e - inset * 1.6
        a, b = y0 + 2.6 + inset, y1 - 1.8 - inset
        d = f"M-4,{b:.2f}L-4,{a:.2f}" + edge(min(w, x), a, seed + k, 0.4)
        if right is None:
            d += f"L{w + 4},{a:.2f}L{w + 4},{b:.2f}" + f"L{w},{b:.2f}"
        else:
            r = random.Random(seed + 9 + k)
            d += f"Q{x + .8:.2f},{a:.2f} {x + .8:.2f},{a + 1.5:.2f}"
            y = a + 1.5
            while y < b - 4:
                d += f"Q{x + r.uniform(-.5, 1):.2f},{y + 1.7:.2f} {x + r.uniform(0, .6):.2f},{y + 3.4:.2f}"
                y += 3.4
            d += f"Q{x + .8:.2f},{b:.2f} {x - .6:.2f},{b:.2f}"
        d += "L-4,%.2fZ" % b
        s += path(d, color)
    for x in nick or ():
        s += path(f"M{x - 1.9},{y0 - .1}L{x - .3},{y0 + 3.6}Q{x},{y0 + 4.4} {x + .3},{y0 + 3.6}L{x + 1.9},{y0 - .1}Z", out)
        s += path(f"M{x - 1},{y0 - 1}L{x},{y0 + 2.2}L{x + 1},{y0 - 1}Z", "#000", 'data-cut="1"')
    return s


def roll(c):
    """The rolled-up end of the Menu and Items tabs, 16 x 32."""
    out, dark, mid, light = c
    s = path("M7,8C6,6.5 6.6,4.2 8.6,4H12C14,4.2 14.6,6.5 13.6,8L13.2,25H7.4Z", out)
    s += path("M8,8.2C7.3,7 7.8,5.2 9.2,5.1H11.5C12.9,5.2 13.4,7 12.7,8.2L12.3,25H8.4Z", dark)
    s += path("M8.6,8.2C8.2,7.2 8.6,6 9.6,6H10.8C11.6,6.2 11.9,7.2 11.5,8.2L11.1,25H9Z", mid)
    s += path("M9.1,8.4C8.9,7.4 9.2,6.8 9.8,6.8C10.4,6.8 10.6,7.4 10.4,8.4L10,24H9.4Z", light)
    s += rect(4.9, 24.1, 9.4, 7.9, out, 3.6) + rect(5.9, 25.1, 7.4, 5.9, dark, 2.7)
    s += path("M7.4,28.6A2.4,2.1 0 1 1 11.8,28.6A1.7,1.5 0 0 1 8.7,28.2A1,.9 0 0 1 10.4,27.9", "none", f'stroke="{light}" stroke-width=".75" stroke-linecap="round"')
    return s


def rupee(x, y, w, h, c, rim, line_):
    dark, mid, bright, light = c
    k = h * 0.27
    hexa = lambda i: (f"M{x + w / 2},{y + i}L{x + w - i * .8},{y + k + i * .35}V{y + h - k - i * .35}"
                      f"L{x + w / 2},{y + h - i}L{x + i * .8},{y + h - k - i * .35}V{y + k + i * .35}Z")
    s = path(hexa(0), rim, f'stroke="{rim}" stroke-width=".6" stroke-linejoin="round"')
    if line_:
        s += path(hexa(1.2), line_)
    i = 2.1 if line_ else 1.3
    L, R, T, B, M = x + i * .8, x + w - i * .8, y + i, y + h - i, x + w / 2
    t, b = y + k + i * .35, y + h - k - i * .35
    a, z, ti, bi = L + (R - L) * .27, R - (R - L) * .27, t + (b - t) * .12, b - (b - t) * .12
    s += path(hexa(i), mid)
    s += path(f"M{M},{T}L{L},{t}L{a},{ti}L{M},{T + (ti - T) * .55}Z", light)
    s += path(f"M{M},{T}L{R},{t}L{z},{ti}L{M},{T + (ti - T) * .55}Z", bright)
    s += path(f"M{L},{t}L{a},{ti}V{bi}L{L},{b}Z", bright)
    s += path(f"M{R},{t}L{z},{ti}V{bi}L{R},{b}Z", mid)
    s += path(f"M{M},{B}L{L},{b}L{a},{bi}L{M},{B - (B - bi) * .55}Z", mid)
    s += path(f"M{M},{B}L{R},{b}L{z},{bi}L{M},{B - (B - bi) * .55}Z", dark)
    s += path(f"M{M},{T + (ti - T) * .55}L{z},{ti}V{bi}L{M},{B - (B - bi) * .55}L{a},{bi}V{ti}Z", bright)
    s += path(f"M{M},{T + (ti - T) * .55}L{a},{ti}V{bi}L{M - w * .04},{bi}Z", light)
    return s


def speech(r, rim, under, fill, shade="", x=0, h=90):
    """The left of a message's box, on through its right side (from `x`: -20 for the part after it), `h` high."""
    return rect(x, 0, 120, h, rim, r) + rect(x + 1, 1, 120, h - 2, under, r - 1) + rect(x + 2, 2, 120, h - 4, fill, r - 2) + shade


def ph():
    d = {}
    d["speech"] = speech(12, "#aaaaaa", "#e3e3e3", "#fbfbfb")
    d["speech_on"] = speech(12, "#aaaaaa", "#e3e3e3", "#fbfbfb", x=-20)
    d["answer"] = speech(11, "#aaaaaa", "#e3e3e3", "#fbfbfb", h=24)
    d["answer_on"] = speech(11, "#aaaaaa", "#e3e3e3", "#fbfbfb", x=-20, h=24)
    rim, body, shine = "#a82828", "#d86c6c", "#e89090"
    under = heart(2, 4, 11, 10.3, "#080404") + heart(2, 3, 11, 10.1, "#fff")
    glint = lambda x, y, r=.62: circle(x, y, r, "#fff")
    d["heart"] = under + heart(3.2, 4.2, 8.6, 7.9, rim) + heart(4.1, 5, 6.8, 5.9, body) + glint(9.5, 6.4)
    d["heart_empty"] = under + heart(4, 5, 7, 6.3, "#c0c0c0")
    d["heart_big"] = heart(2, 3, 11, 10, rim) + heart(2.9, 3.8, 9.2, 8.1, "#c85050") + heart(3.7, 4.3, 7.4, 6.4, body) + glint(10.4, 5.5, .7)
    d["heart_mid"] = heart(2, 3, 11, 10, rim) + heart(4, 5, 7, 6.2, "#c04848") + heart(4.6, 5.5, 5.8, 5, body) + glint(10.4, 5.5, .7)
    d["heart_small"] = heart(3, 4, 9, 7.2, rim) + glint(9.5, 6.4)
    d["heart_ship"] = (heart(2, 4, 11, 10.3, "#040468") + heart(2, 3, 11, 10.1, "#fff") + heart(3.2, 4.2, 8.6, 7.7, "#00a850")
                       + glint(9.5, 6.4))
    d["rupee"] = rupee(3, .2, 10, 15.6, ("#107c10", "#08a80c", "#30e028", "#b0f8a8"), "#fff", "#402810")
    for i in range(10):
        d[f"n{i}"] = digit(i, "#fff", "#402810", 12.1, 11)
        d[f"g{i}"] = digit(i, "#1cf808", "#084008", 12.1, 11)
    d["box"] = rect(1, 1, 28, 28, "#000", 3.4) + rect(2, 2, 26, 26, "#f8f8f8", 2.6) + rect(4, 4, 22, 22, "#282828", 1.3) + rect(4.6, 4.6, 20.8, 20.8, "#000", 1)
    d["menu_tab"] = ('<g clip-path="inset(0 0 0 0)">' + f'<g transform="translate(0 6)">{paper(47, GREEN, 44.4, 3, (5.2, 34.5), 4, 26)}</g></g>'
                     + rect(47, 0, 12, 34, "#000", 0, 'data-cut="1"')
                     + f'<g transform="translate(40 0)">{roll(GREEN)}</g>'
                     + text("Menu", 5.4, 36.4, 25.4, 12.4, "#fff", "#123214", 2.6))
    d["items_tab"] = f'<g transform="translate(0 -2)">{paper(40, ORANGE, None, 5, (4.4, 34.5), 4, 26)}</g>' + text("Items", 1, 32.6, 16.6, 12.4, "#fff", "#541404", 2.6)
    d["items_roll"] = (f'<g transform="translate(-40 6)">{paper(47, ORANGE, 44.4, 3, (), 4, 26)}</g>'
                       + rect(7, 0, 12, 34, "#000", 0, 'data-cut="1"') + roll(ORANGE))

    r = random.Random(4)
    pts = []
    for i in range(18): pts.append((1.2 + 36.2 * i / 18, 1.2 + r.uniform(-.5, .5)))
    for i in range(10): pts.append((37.4 + r.uniform(-.5, .5), 1.2 + 20 * i / 10))
    for i in range(18): pts.append((37.4 - 36.2 * i / 18, 21.2 + r.uniform(-.5, .5)))
    for i in range(10): pts.append((1.2 + r.uniform(-.5, .5), 21.2 - 20 * i / 10))
    ragged = "M" + "L".join(f"{x:.2f},{y:.2f}" for x, y in pts) + "Z"
    d["save"] = (path(ragged, "#481000", 'transform="translate(1 1)"') + path(ragged, "#c03c04", 'stroke="#c03c04" stroke-width=".6" stroke-linejoin="round"')
                 + rect(3, 3, 32.8, 16.4, "#f89c28", 1.2) + rect(4, 4, 30.8, 14.4, "#f8c040", 1) + rect(4.9, 5, 29, 12.4, "#f8e468", .8)
                 + text("Save", 6.8, 31, 14.7, 10.6, "#fff", "#b83404", 2.4))

    label = lambda s, x0, x1, base, size: (f'<g transform="translate(1 1)">{text(s, x0, x1, base, size, "#609460", "#609460", 3)}</g>'
                                           + text(s, x0, x1, base, size, "#fff", "#402810", 3))
    d["collection"] = (
        path("M14.4,4.6L14,2.6C16,2 24,2 26.4,2.6L26,4.6C24.6,5.4 24.4,6.6 25,7.6C27.6,9.6 28,13 27.4,19H12.6C12,13 12.6,9.8 15.4,7.8C16,6.6 15.8,5.4 14.4,4.6Z",
             "#5c9058", 'transform="translate(.9 .3)" stroke="#5c9058" stroke-width="1.4"')
        + path("M14.4,4.6L14,2.6C16,2 24,2 26.4,2.6L26,4.6C24.6,5.4 24.4,6.6 25,7.6C27.6,9.6 28,13 27.4,19H12.6C12,13 12.6,9.8 15.4,7.8C16,6.6 15.8,5.4 14.4,4.6Z",
               "#b89040", 'stroke="#402810" stroke-width="1.4" stroke-linejoin="round"')
        + path("M22,8.4C24.2,10.6 24.4,14 24,19H27C27.6,13 27.2,10 25,7.8C24.4,6.6 24.6,5.4 26,4.6L26.2,3L22.6,2.8C22.4,5 21.4,6.6 22,8.4Z", "#8c6444")
        + line("M16.4,4.4L16.9,6.4M19.6,4.2V6.4M23.4,4.4L22.8,6.4", "#7c5424", .6)
        + line("M15.6,7.6C18,8.6 22.6,8.6 25,7.6", "#3090f0", 1.3) + line("M16.2,7.5C17.6,8 19,8.1 20,8.1", "#c8d8f8", .7)
        + line("M25.4,7.6C27,6.4 28.6,7 27.6,8.4C26.8,9.6 28.4,10.4 27.2,11.8", "#3090f0", 1)
        + label("Collection", 3.2, 36.6, 26.4, 9.6))
    sheet = "M12.4,5.2L25.6,5V19H11.2V11L12.4,10Z"
    d["map"] = (path(sheet + "M26.4,4H30.4V19.4H26.4Z", "#609460", 'transform="translate(1 1)" stroke="#609460" stroke-width="1.4"')
                + path(sheet, "#e8f080", 'stroke="#402810" stroke-width="1.6" stroke-linejoin="round"')
                + path("M14.6,8.2C18,7.4 21,8 24.6,7.6V17H13.8C14.4,14 14,11 14.6,8.2Z", "#ccc450") + line("M15.6,14.6C17,11 19,14 20.4,11.4S22.6,10.6 23.4,9.4", "#a89c38", .7)
                + rect(26, 3.6, 4.6, 14.6, "#d8dc64", 1.2, 'stroke="#402810" stroke-width="1.4"') + rect(27, 4.6, 1.3, 12.4, "#f0f8a0", .6)
                + label("Map", 10.4, 29.4, 26.8, 12))
    for n, c, sh in (("arrow", "#123214", "#207020"), ("arrow2", "#541404", "#c03c04")):
        tri = "M5,1.4V19.6L14.2,10.5Z"
        d[n] = (path(tri, sh, f'transform="translate(1 1)" stroke="{sh}" stroke-width="1.6" stroke-linejoin="round"')
                + path(tri, c, f'stroke="{c}" stroke-width="1.8" stroke-linejoin="round"') + path("M6.2,3.8V17.2L13,10.5Z", "#fff", 'stroke="#fff" stroke-width=".5" stroke-linejoin="round"'))
    for n, c in (("bar", GREEN), ("tray", ORANGE)):
        d[n + "_mid"] = paper(32, c, None, 11, (26.4,))
        d[n + "_a"] = paper(32, c, 13, 12, (2.4, 23.6))
        d[n + "_b"] = paper(16, c, 12.6, 13, (2.4,))
    d["tray_c"] = paper(32, ORANGE, 28.4, 14, (18.4,))
    r = random.Random(7)
    p = [(6 + 20 * i / 7, 8 + r.uniform(-.4, .4)) for i in range(7)] + [(26 + r.uniform(-.4, .4), 8 + 20 * i / 7) for i in range(7)]
    p += [(26 - 20 * i / 7, 28 + r.uniform(-.4, .4)) for i in range(7)] + [(6 + r.uniform(-.4, .4), 28 - 20 * i / 7) for i in range(7)]
    d["slot"] = f'<g transform="translate(0 -.6)">' + path("M" + "L".join(f"{x:.2f},{y:.2f}" for x, y in p) + "Z", "#f8b024", 'stroke="#f8b024" stroke-width=".8" stroke-linejoin="round"') + "</g>"
    flask = "M13.8,13.6V11.4H18.2V13.6H19.2C22,14.6 23,17 22.8,19.4C22.6,23 20,25 16,25S9.4,23 9.2,19.4C9,17 10,14.6 12.8,13.6Z"
    d["off_slot"] = (paper(32, GREY, 28.4, 14, (18.4,)) + path(flask, "#c0c0c0", 'stroke="#746c74" stroke-width="1" stroke-linejoin="round"')
                     + path("M10.6,19.4C13,18.4 18,20.4 21.6,19.2C21.4,22.4 19.2,24 16,24S10.8,22.4 10.6,19.4Z", "#989098") + line("M13,13.7H19", "#746c74", .9))
    d["off_end"] = paper(8, GREY, 5.6, 14)
    d["it_bomb"] = (circle(8.5, 9.3, 6.3, "#140808") + circle(8, 9, 5.9, "#003c84") + circle(7.1, 8.7, 4.7, "#0a68f0")
                    + path("M3.9,5C3.6,3 6,1.2 8.1,1.3S12.2,2.8 12,5C10.4,6.6 5.6,6.6 3.9,5Z", "#6c6c6c", 'stroke="#140808" stroke-width=".5"')
                    + path("M4.5,4.7C4.5,3.2 6.2,2 7.7,1.9C6.6,3 6.4,4.4 6.8,5.7C5.8,5.6 5,5.2 4.5,4.7Z", "#c0c0c0")
                    + line("M8,2.6L8.4,.4", "#140808", 2) + line("M8,2.8L8.4,.5", "#f8d800", 1.1)
                    + '<ellipse cx="5" cy="7.8" rx="1.1" ry=".85" fill="#e8f4ff" transform="rotate(-35 5 7.8)"/>')
    d["it_boomerang"] = (line("M2,0V11.6L4.4,13H15", "#140808", 4.6) + line("M1.6,-1V11.4L4,12.6H14", "#b08800", 2.9) + line("M1.5,1V5M6.4,12.5H11.6", "#f8f400", 1.1)
                         + path("M-.4,7.4L3,5.9L4.2,8.4L7,9.2L6.4,13.9H1.6L-.4,12Z", "#8c9898", 'stroke="#646464" stroke-width=".5"')
                         + path("M-.4,13.8V11.8L1.4,12.2V14Z", "#f8f400") + circle(3, 10, 1.15, "#780c0c") + circle(2.8, 9.8, .8, "#f02020") + rect(13, 11.1, 2, 2.8, "#8c9898", .6))

    stripes = "".join(rect(-1, y, 40, 1, "#e2eeea" if 2 < y < 20 else "#c4dcd4") for y in range(2, 22, 2))
    frame = rect(-1, 0, 40, 1, "#9cc4bc") + rect(-1, 22, 40, 1, "#9cc4bc")
    d["card_mid"] = rect(-1, 0, 40, 23, "#fff") + stripes + frame
    comb = "M40,0H1"
    for y in range(23):  # (the threads at the end of the banner, longest at its top and bottom)
        e = 1 + 4.6 * math.sin(math.pi * (y + .5) / 23) ** .8 + (1.6 if y % 2 else 0) * (0 if y in (0, 22) else 1)
        comb += f"L{e + .7:.2f},{y}Q{e:.2f},{y + .1:.2f} {e:.2f},{y + .5:.2f}Q{e:.2f},{y + .9:.2f} {e + .7:.2f},{y + 1}"
    d["card_end"] = f'<clipPath id="comb"><path d="{comb}H40Z"/></clipPath><g clip-path="url(#comb)">{d["card_mid"]}</g>'
    import controls
    import landmarks
    import maps
    import icons
    import timer
    for n in ("heart", "heart_big", "heart_mid", "heart_small"):
        d[n + "_q"] = d[n]
    lit = lambda s, a, b: s.replace(a, b)
    d["menu_tab_es"] = d["menu_tab"].replace(">Menu<", ">Men&#250;<")
    d["menu_tab_on_es"] = lit(d["menu_tab_es"], 'fill="#fff" stroke="#fff"', 'fill="#10bc08" stroke="#10bc08"')
    d["menu_tab_on"] = lit(d["menu_tab"], 'fill="#fff" stroke="#fff"', 'fill="#10bc08" stroke="#10bc08"')
    d["items_tab_on"] = f'<g transform="translate(16 8)">{lit(d["items_tab"], 'fill="#fff" stroke="#fff"', 'fill="#f80808" stroke="#f80808"')}</g>'
    d["route_on.0"] = f'<g transform="translate(-14 -8)">{text("Route", 14.8, 44, 18.6, 11.4, "#80c8f0", "#fff", 2.6)}</g>'
    d["bar_end.1"] = paper(32, GREEN, 28.4, 14, (18.4,))
    import collection
    import treasures
    import creatures
    import extra
    d |= icons.ph()
    return d | controls.ph() | maps.ph() | landmarks.ph() | timer.ph() | extra.ph(d) | creatures.ph() | collection.ph() | treasures.ph()


def st():
    d = {}
    d["speech"] = speech(12, "#61615a", "#d2d2ca", "#fbfbfb", '<linearGradient id="pearl" gradientUnits="userSpaceOnUse" x1="3.5" y1="3.5" x2="12" y2="12">'
                         '<stop offset="0" stop-color="#d2d2ba"/><stop offset=".5" stop-color="#efefdc"/><stop offset="1" stop-color="#fbfbfb"/></linearGradient>'
                         + rect(2, 2, 90, 90, "url(#pearl)", 10))
    import controls
    import landmarks
    import maps
    import icons  # (it uses this file's shapes)
    hi, mid, lo = "#fc3c68", "#e41c50", "#ac0c3c"

    def h(x, y, w, hh, c=(lo, mid, hi), glint=True):
        s = heart(1.2, 4, 13.8, 11.4, "#282828") + heart(1, 3, 13.2, 10.9, "#282828", 'stroke="#282828" stroke-width=".06"') + heart(1.1, 3.1, 13, 10.9, "#fff")
        s += heart(x, y, w, hh, c[0]) + heart(x + w * .05, y + hh * .05, w * .8, hh * .8, c[1]) + heart(x + w * .1, y + hh * .08, w * .6, hh * .6, c[2])
        if glint:
            s += f'<ellipse cx="{x + w * .26}" cy="{y + hh * .27}" rx="{w * .12}" ry="{hh * .11}" fill="#fff" transform="rotate(-30 {x + w * .26} {y + hh * .27})"/>'
        return s
    d["heart"] = h(2.9, 4.6, 9.4, 7.9)
    d["heart_big"] = h(2, 3.8, 11.2, 9.5)
    d["heart_mid"] = h(2.9, 4.6, 9.4, 7.9, ("#b41444", "#ec2c5c", "#fc5c80"))
    d["heart_small"] = h(4.2, 5.6, 6.8, 6)
    d["heart_empty"] = h(2.5, 4.3, 10.2, 8.5, ("#808080", "#747474", "#686868"), False)
    d["rupee"] = (f'<g transform="translate(1 1)">{rupee(2.2, 2.2, 11.4, 18.8, ("#282828",) * 4, "#282828", None)}</g>'
                  + rupee(2.2, 2.2, 11.4, 18.8, ("#087008", "#08a008", "#28dc10", "#98fc50"), "#fff", None))
    for i in range(10):
        d[f"n{i}"] = digit(i, "#fff", "#282828", 12.2, 12)
        d[f"g{i}"] = digit(i, "#94e404", "#000", 12.2, 12)
    # (its quarters lie over each other in the middle: round the middle of the whole, 44 wide)
    d["ring"] = (circle(22, 22, 18, "#282828") + circle(22, 22, 17.1, "#fff") + circle(22, 22, 13.8, "#c8d0d0") + circle(22, 22, 13.4, "#282828")
                 + circle(22, 22, 8, "#686868") + rect(24, -2, 12, 40, "#000", 0, 'data-cut="1"') + rect(-2, 24, 40, 12, "#000", 0, 'data-cut="1"'))
    d["pick"] = circle(16, 16, 15, "#a8a8a8") + circle(16, 16, 14.3, "#fff") + circle(16, 16, 11.3, "#a84010") + circle(16, 16, 10.7, "#702c18")
    d["menu_label"] = f'<g transform="translate(0 1.2)">{text("Menu", 1.8, 30.4, 11.6, 11.4, "#308804", "#308804", 2.6)}</g>' + text("Menu", 1.8, 30.4, 11.6, 11.4, "#fff", "#000", 2.6)

    wood, vein, rust = "#702c18", "#784828", "#b04410"
    wave = lambda y, t, c, x0=-2, x1=66: path(
        f"M{x0},{y}" + "".join(f"q4,-{a} 8,0t8,0" for a in [1.6] * int((x1 - x0) / 16 + 1)) + f"v{t}" + "".join(f"q-4,{a} -8,0t-8,0" for a in [1.6] * int((x1 - x0) / 16 + 1)) + "Z", c)
    d["tab"] = (rect(0, 0, 55, 40, "#000", 5) + rect(1, 1, 53, 40, "#e07c08", 4.2) + rect(2, 2, 51, 40, wood, 3.4)
                + '<clipPath id="tb"><rect x="2" y="2" width="51" height="40" rx="3.4"/></clipPath><g clip-path="url(#tb)">' + wave(7, 3, vein) + wave(17, 3, vein) + "</g>"
                + '<ellipse cx="27.5" cy="13" rx="21.6" ry="9.1" fill="#388c04"/><ellipse cx="27.5" cy="12.8" rx="20.8" ry="8.4" fill="#8cdc04"/>'
                + '<ellipse cx="27.5" cy="9.4" rx="16.5" ry="3.4" fill="#b0ec1c"/>')

    def panel(w, c, right, line_, y1=29):
        """A sunk panel in the wood: c its edge, its colour and its waves."""
        s = rect(-2, 0, w + 4, 34, "#000") + rect(-2, 1, w + 4, 33, line_) + rect(-2, 2, w + 4, 32, wood) + rect(-9, 4, right + 10, y1 - 3, vein, 4.4)
        s += rect(-9, 5, right + 9, y1 - 5, c[0], 3.8) + rect(-9, 5, right + 8, y1 - 6, c[1], 3.2)
        cid = f"p{abs(hash((w, right, c[1]))) % 99999}"
        s += f'<clipPath id="{cid}">{rect(-9, 5, right + 8, y1 - 6, "#000", 3.2)}</clipPath><g clip-path="url(#{cid})">{wave(10, 6.5, c[2])}{wave(24, 6.5, c[2])}</g>'
        return s
    gold = ("#f88414", "#f8b824", "#f8a41c")
    d["tray"] = panel(64, gold, 80, rust) + circle(16, 17, 11, "#f88414") + circle(43, 17, 11, "#f88414") + rect(59, -2, 10, 40, "#000", 0, 'data-cut="1"')
    d["tray_end"] = panel(32, gold, 30, rust)
    d["green_end"] = panel(32, ("#308804", "#90e004", "#7ccc04"), 30, "#e07c08")
    woods = lambda w: (rect(-2, -2, w + 8, 40, "#000") + path(f"M{w + 4},1H8.6C4,1 1,4.4 .6,9L0,10H-2V40H{w + 4}Z", rust) + path(f"M{w + 4},2H8.8C4.8,2 1.8,5 1.4,9.6L-2,12V40H{w + 4}Z", wood)
                       + wave(13, 3.6, vein) + wave(26, 3.6, vein))
    d["bar"] = woods(32)
    st.parts = {"heart": h, "panel": panel, "wood": woods}
    d["no_bottle"] = (path("M5.4,5.2H9.6C10.2,6.4 10.2,7.4 9.6,8.4C13,9 14.6,11.4 13.6,14C13,15.4 11.6,16 10.6,16.4C14,17.6 15.4,20 15,22.6C14.6,25.2 12.4,26 7.5,26S.4,25.2 0,22.6"
                           "C-.4,20 1,17.6 4.4,16.4C3.4,16 2,15.4 1.4,14C.4,11.4 2,9 5.4,8.4C4.8,7.4 4.8,6.4 5.4,5.2Z", "#f88414")
                      + circle(3.6, 11.8, 1, "#f8a41c") + circle(11.4, 11.8, 1, "#f8a41c") + path("M4.4,16.6L5.1,18.3L6.8,19L5.1,19.7L4.4,21.4L3.7,19.7L2,19L3.7,18.3Z", "#f8c838"))
    tri = "M1.8,.8H20.4L11.1,15Z"
    d["arrow"] = path(tri, "#000", 'transform="translate(2 1.2)" stroke="#000" stroke-width="1.4" stroke-linejoin="round"') + path(tri, "#78c804", 'stroke="#78c804" stroke-width="1.4" stroke-linejoin="round"') + rect(1.4, .1, 19.4, 1.9, "#98ec10", .9)

    label = lambda s, x0, x1, base, size, sh: ((f'<g transform="translate(.4 1.2)">{text(s, x0, x1, base, size, sh, sh, 2.8)}</g>' if sh else "") + text(s, x0, x1, base, size, "#fff", "#000", 2.8))
    book = "M17,14.2C14,10.6 11,9.2 8.4,8.4L15,1.6C17.6,3 20,5 20.6,6.4C23,5.2 27,5.4 30,6.2L24.4,13.4C21.6,12.8 19,13.2 17,14.2Z"
    d["save"] = (rect(1, 3, 37.6, 25.4, "#000", 5.4) + rect(1.2, 2.2, 35.4, 24.6, "#285430", 4.8) + rect(2, 2.8, 33.8, 22.4, "#049444", 4.2)
                 + '<clipPath id="sv"><rect x="2" y="2.8" width="33.8" height="22.4" rx="4.2"/></clipPath><g clip-path="url(#sv)">'
                 + path("M-2,16L12,1H20L2,22ZM16,30L38,8V18L26,30Z", "#24b868") + "</g>"
                 + path(book, "#b05c08", 'transform="translate(0 1)" stroke="#000" stroke-width="1.6" stroke-linejoin="round"') + path(book, "#d8f0dc", 'stroke="#000" stroke-width="1" stroke-linejoin="round"')
                 + path("M17,14.2C19,13.2 21.6,12.8 24.4,13.4L30,6.2C27,5.4 23,5.2 20.6,6.4Z", "#b8d4c4") + line("M17.2,13.4L20.4,6.8", "#607c70", .7)
                 + line("M12,8L16,3.6M14,9.4L18,5M22,11.4L25.4,7.2", "#90b0a0", .5) + label("Save", 6.6, 30.8, 23.6, 10.8, None))
    d["collection"] = (
        path("M13,20C7,18 8.4,13.6 13.4,11.6C16,13 20,13 22.6,11.4C27,13.6 28,18.6 23,20Z", "#f0a408", 'stroke="#000" stroke-width="1.4" stroke-linejoin="round"')
        + path("M20,12.6C23,14 24.6,17 23,20H25C28,17 26,13 22.6,11.4Z", "#b05c08")
        + path("M12.8,11.8C15,9.4 20,9.4 23.4,11.2C27,7.2 29.6,8 29,11C28.6,13.4 25.6,13.4 23.6,12.4C20,14.6 16,14.2 12.8,11.8Z", "#089850", 'stroke="#000" stroke-width=".9" stroke-linejoin="round"') + line("M14.4,11.9C17,12.9 20,12.9 22.4,11.9", "#50d890", .7)
        + path("M8.8,7.2L10.6,4.2H14.4L16,7.2L13,10.6H11Z", "#f8c820", 'stroke="#402808" stroke-width=".9" stroke-linejoin="round"') + path("M10.6,7L11.6,5.2H13L12.4,7.2Z", "#fff8d0")
        + path("M14.8,6.2L18,1.4L23,.8V7L20.4,10H17Z", "#20b070", 'stroke="#000" stroke-width="1" stroke-linejoin="round"') + path("M17,5.8L18.9,2.8L21.4,2.4V6L19,7.6Z", "#d8f8e8")
        + label("Collection", 1.6, 37, 26.2, 9.8, "#702c18"))
    sheet = "M3,2.6L16,4.6V18H3.4L4.2,10Z"
    d["map"] = (path(sheet + "M16.6,4C19,1 26,1 28,4.6L28.4,14L25,18H16.6Z", "#702c18", 'transform="translate(1 .8)" stroke="#702c18" stroke-width="1.6" stroke-linejoin="round"')
                + path(sheet, "#f88414", 'stroke="#702c18" stroke-width="1.4" stroke-linejoin="round"') + path("M6,7L15,7.6V15L6.6,15.6Z", "#a8a8a8")
                + path("M6,7L15,7.6V9.4C12,9 10,11 8,9.4L6.2,10Z", "#f8dc80") + line("M12,15C13,13 13,12 15,11.4", "#f8dc80", 1)
                + path("M16.6,6C17,3 20,2 23,2S28.4,3.4 28,6L28.4,13.6C27,16.4 23,17.4 18,17L16.6,14Z", "#f88414", 'stroke="#702c18" stroke-width="1.2" stroke-linejoin="round"')
                + path("M18.2,7.4H20.8V16.4H18.4Z", "#f8c838") + path("M24,8L27.4,7V13.4C26.4,15 25,16 23.4,16.4Z", "#b85410")
                + line("M18,5.6C20,7.4 25.4,7.2 27,5.2M20,4.6C21,3.4 24.6,3.4 25,4.6C24.4,5.6 22.4,5.6 21.8,4.8", "#702c18", .9)
                + label("Map", 3.2, 25.8, 24.8, 12, "#702c18"))
    pale = "M6.4,5.6C7,2.6 9,1.6 13,1.8L19,3.4L25,2.4C28.4,2.4 29.4,4.4 29.4,7L28.6,18H7.4L7.6,11Z"
    d["railmap"] = (path(pale, "#702c18", 'transform="translate(1.4 .8)" stroke="#702c18" stroke-width="1.6"') + path(pale, "#80988c", 'stroke="#000" stroke-width="1.6" stroke-linejoin="round"')
                    + path("M8.4,7.4C9,5.6 10,5 13,5L19,6L25,5.2C27,5.2 27.6,6.6 27.4,8.4L26.8,18H8.6Z", "#d8f0dc")
                    + path("M12,8L15.4,7L17,9L20,8.6L18,11L21,13.4L26.8,15V18H14L12.4,15H8.8V11.6L12,11Z", "#285830") + line("M8.8,11.6L13.6,11.8L15.4,9.4V6.6M13.6,11.8L16.4,14.2L23.4,15.4", "#f0a80c", .9)
                    + label("RailMap", 3, 33.6, 25.4, 10.8, "#702c18"))

    d["it_bomb"] = (circle(10.9, 12.6, 9.6, "#000") + circle(9.9, 11.8, 9.6, "#000") + circle(9.9, 11.8, 8.8, "#203890") + circle(8.8, 11.4, 7.4, "#2060d8")
                    + path("M13,4.6C16,7 17,12 13.6,16C16.6,14 18,8 14.6,5Z", "#2c50b8", 'opacity=".7"')
                    + path("M1.8,6.6C.8,4.4 2.6,1.8 5.4,1.8S9.6,3.6 9,6.4C8.4,9 6.6,10 4.8,9.6S2.4,8 1.8,6.6Z", "#98a8a8", 'stroke="#000" stroke-width=".8"')
                    + path("M2,6.4C1.4,4.8 3,3 5,3S7.6,4.6 7,6.4S5,8.6 4,8.4S2.2,7.2 2,6.4Z", "#f4f8f8") + line("M4.4,5.2L2.2,2.4", "#000", 2.4) + line("M4.6,5.4L2.2,2.5", "#e87000", 1.5)
                    + path("M5.4,10.4L6,11.9L7.5,12.5L6,13.1L5.4,14.6L4.8,13.1L3.3,12.5L4.8,11.9Z", "#fff"))
    # (the bow of two bones, its string, and an arrow across it)
    bone = "M-4.6,-1.4C-6.4,-3.4 -3.4,-4.6 -2.8,-2.4C-1,-1.4 1,-1.4 2.8,-2.4C3.4,-4.6 6.4,-3.4 4.6,-1.4C6.6,-.2 5.6,2.4 3.4,1.4C1.4,.9 -1.4,.9 -3.4,1.4C-5.6,2.4 -6.6,-.2 -4.6,-1.4Z"
    two = lambda c, k: (path(bone, c, f'transform="translate(15.6 6.6) rotate(-4) scale({k})"') + path(bone, c, f'transform="translate(6.6 17) rotate(82) scale({k})"'))
    d["it_bow"] = (line("M19.9,8.5V14C19.6,17.4 17,19.8 11,19.8", "#181818", 2.6) + line("M19.6,9.5V14C19.2,17 16.6,19.4 11.4,19.5", "#f8f8f8", .8)
                   + f'<g stroke="#181818" stroke-width="1.7" stroke-linejoin="round">{two("#181818", 1)}</g>' + two("#b05018", 1) + two("#e08000", .86)
                   + line("M11.4,6.4C13.6,6 17,6.2 19,5.8M6.2,13.6C6.6,16 6.8,18.6 7,20.6", "#f8c800", 1.1)
                   + "".join(circle(x, y, a, "#fff") for x, y, a in ((11.4, 4.9, .75), (12.2, 7.2, .8), (19.4, 4.7, .7), (20, 7.3, .75), (4.6, 11.7, .8), (6.9, 13.1, .75), (4.9, 20.6, .7), (7.4, 21, .7)))
                   + line("M5.4,5L16.8,17.4", "#181818", 3.4) + line("M5.6,5.2L16.4,17", "#a84c14", 1.9) + line("M6,5.2L15.8,16", "#f0a808", .8)
                   + path("M13.4,15.6L17,13.8L19,15.4L16.2,19.4L14.6,18.4Z", "#6c3028", 'stroke="#181818" stroke-width=".9" stroke-linejoin="round"')
                   + path("M.8,.8L3,2L7,.8V6.4L5.4,8L.8,7L2,3.6Z", "#686868", 'stroke="#181818" stroke-width="1.3" stroke-linejoin="round"')
                   + path("M1.2,1.2L3,2.2L6.6,1.2L5.6,5.4L3.4,4Z", "#e4e4e4") + line("M3.2,3.2L4.8,4.9", "#a8f000", .9))
    card = lambda w: (rect(-2, 1.8, w + 4, 26, "#583048") + rect(-2, 3.6, w + 4, 22.4, "#383028") + rect(-2, 4.6, w + 4, 20.4, "#c8b0c0")
                      + rect(-2, 6.8, w + 4, 16.8, "#e8e8e8"))
    d["card_mid"] = card(16)

    def brick(x0, y0, x1, y1, seed):
        r = random.Random(seed)
        j = lambda v: v + r.uniform(-.35, .35)
        c = 1.0
        o = [(x0 + c, y0), (x1 - c, y0), (x1, y0 + c), (x1, y1 - c), (x1 - c, y1), (x0 + c, y1), (x0, y1 - c), (x0, y0 + c)]
        o = [(j(x), j(y)) for x, y in o]
        s = path("M" + "L".join(f"{x:.2f},{y:.2f}" for x, y in o) + "Z", "#383028", 'stroke="#383028" stroke-width=".8" stroke-linejoin="round"')
        f = [(x - (.7 if x > (x0 + x1) / 2 else -.1), y - (1.2 if y > (y0 + y1) / 2 else -.1)) for x, y in o]
        s += path("M" + "L".join(f"{x:.2f},{y:.2f}" for x, y in f) + "Z", "#605038", 'stroke="#605038" stroke-width=".4" stroke-linejoin="round"')
        w, hh = x1 - x0, y1 - y0
        t = [(x0 + .9, y0 + .8), (x0 + w * .82, y0 + .8), (x0 + w * .62, y0 + hh * .6), (x0 + w * .3, y0 + hh * .74), (x0 + .9, y0 + hh * .72)]
        return s + path("M" + "L".join(f"{j(x):.2f},{j(y):.2f}" for x, y in t) + "Z", "#886c4c", 'stroke="#886c4c" stroke-width=".5" stroke-linejoin="round"')
    d["card_a"] = (f'<clipPath id="ca"><path d="M12,1.8H44V27.8H16L13,24L15,19L9,17L12,11Z"/></clipPath><g clip-path="url(#ca)">{card(40)}'
                   + path("M10,4.6H37L33,12L27,17L31,20L24,25H10Z", "#c8b0c0") + "</g>"
                   + brick(6.2, .4, 20.6, 11, 1) + brick(22.2, .4, 36.4, 11, 2) + brick(2, 12.6, 9.8, 19, 3) + brick(11.4, 12.6, 29.6, 19, 4)
                   + brick(31.4, 13.6, 39.4, 18.8, 5) + brick(7.2, 20.6, 23.8, 27.2, 6) + brick(25.4, 21.6, 30.2, 27, 7))
    it = icons.st()
    lit = lambda s: s.replace('fill="#fff" stroke="#fff"', 'fill="#f06400" stroke="#f06400"')
    d["menu_label_on.0"], d["route_label_on.0"] = lit(d["menu_label"]), lit(it["route_label"])
    d["route_label_on.1"] = f'<g transform="translate(-16 0)">{d["route_label_on.0"]}</g>'
    d["tab_l"], d["route_l"], d["heart_full"] = d["tab"], it["route_l"], d["heart_big"]
    d["flask_r.0"] = it["liquid_p"].replace("#3c1870", "#d42858").replace("#a058ff", "#ff7098")
    import treasures
    import cargo
    import creatures
    import extra
    return d | it | controls.st() | maps.st(d | it) | landmarks.st() | extra.st(d | it, st.parts) | creatures.st() | cargo.st() | treasures.st()
