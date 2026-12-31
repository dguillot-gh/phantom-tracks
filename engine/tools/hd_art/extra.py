"""The lit, dark and small versions of what the other files draw (labels, frames, numbers, hearts), and the rest of the maps' pictures."""
import math

from drawings import circle, digit, heart, line, path, rect, rupee, text
from icons import button, inked
from maps import INK, back, ellipse, eyes, group, link, orb, skull, zelda

BARK = "#301800"


def recolour(s, c):
    """`c`: old and new colours in turn, all changed at once."""
    c = dict(zip(c.split()[::2], c.split()[1::2]))
    out = s
    for i, a in enumerate(c):
        for q in ('"%s"',):
            out = out.replace(q % a, q % f"@{i}@")
    for i, b in enumerate(c.values()):
        out = out.replace(f'"@{i}@"', f'"{b}"')
    return out


def fitted(s, a, b):
    """The drawing with its box a (x0, y0, x1, y1) brought onto the box b."""
    kx, ky = (b[2] - b[0]) / (a[2] - a[0]), (b[3] - b[1]) / (a[3] - a[1])
    return f'<g transform="translate({b[0] - a[0] * kx:.3f} {b[1] - a[1] * ky:.3f}) scale({kx:.4f} {ky:.4f})">{s}</g>'


def turned(s, a, x, y):
    return f'<g transform="rotate({a} {x} {y})">{s}</g>'


def disc(x, y, *rings):
    return "".join(circle(x, y, r, c) for r, c in rings)


def console(screen, shade):
    """The two screens' sign, 16 x 16."""
    return (rect(1, 1, 15, 15, shade, 1) + rect(0, 0, 14.4, 15, "#100808", 1.2) + rect(1, 1, 12.4, 6, "#fff", .5) + rect(1, 1, 12.4, 5, "#b4b4b4", .5) + rect(3, 1.4, 8, 4.2, screen, .3)
            + rect(1, 8, 12.4, 5.8, "#fff", .5) + rect(3.4, 9, 7.6, 3.4, "#948b8b", .3) + line("M1.4,10.8H3M2.2,10V11.6", "#100808", .6) + circle(12.2, 10, .45, "#100808") + circle(12.2, 11.8, .45, "#100808"))


def sign(plus, c, ink, x=0):
    d = "M1.6,4.5H6.4" + ("M4,2.1V6.9" if plus else "")
    return line(d, ink, 3.1, 'style="stroke-linecap:square"') + line(d, c, 1.2, 'style="stroke-linecap:square"')


def cone(c):
    """Where someone looks: a wedge, its point down, 32 wide."""
    return path("M5,1.6C10,-.2 22,-.2 27,1.6C28.6,2.4 28.8,3.8 28.2,5.4L19.6,27C18.8,29 13.2,29 12.4,27L3.8,5.4C3.2,3.8 3.4,2.4 5,1.6Z", c)


def horns(c, ink):
    return inked("M4.4,5.6C1.6,5.4 .6,3.2 1.2,.8L3.2,2.6L5.8,3.4ZM11.6,5.6C14.4,5.4 15.4,3.2 14.8,.8L12.8,2.6L10.2,3.4Z", c, ink, 1)


def dark_skull(eye, glow, how, top=0):
    """A dark skull with shining eyes; how: its horns ("up", "side", "") and a spike on its head."""
    s = ""
    if "up" in how:
        s += horns("#5a524a", INK)
    if "side" in how:
        s += line("M1,4.4L4.4,7.2M15,4.4L11.6,7.2", INK, 2) + line("M1.2,4.6L4.4,7.2M14.8,4.6L11.6,7.2", "#5a524a", .7)
    if "spike" in how:
        s += path("M8,.4L9.4,4.4H6.6Z", INK, f'stroke="{INK}" stroke-width=".8"')
    s += inked("M8,3.6C11.8,3.6 13.6,5.8 13.4,8.8C13.3,10.4 12.6,11.4 11.6,12V15H4.4V12C3.4,11.4 2.7,10.4 2.6,8.8C2.4,5.8 4.2,3.6 8,3.6Z", "#393129", INK, 1.2) + path("M4,8C4,5.8 5.6,4.6 8,4.6S11.4,5.4 12,6.8C9.6,5.8 6,6 4,8Z", "#5a524a")
    s += ellipse(5.6, 9, 1.8, 1.9, eye) + ellipse(10.4, 9, 1.8, 1.9, eye) + ellipse(5.8, 8.8, .9, 1, glow) + ellipse(10.2, 8.8, .9, 1, glow)
    return s + line("M6.4,12.8V14.8M8,12.8V14.8M9.6,12.8V14.8", INK, .7)


def jelly(c):
    dark, mid, light = c
    return (path("M8,1.2C12.4,1.2 14.8,3.8 14.8,7.4C14.8,9 14.2,10 13.4,10.6V13.4C12.4,14 11.6,13.6 11.2,12.6C10.4,14 8.8,14 8,12.8C7.2,14 5.6,14 4.8,12.6C4.4,13.6 3.6,14 2.6,13.4V10.6C1.8,10 1.2,9 1.2,7.4C1.2,3.8 3.6,1.2 8,1.2Z", dark)
            + path("M8,2C12,2 14,4.2 14,7.2C14,9 13,10.4 11.4,11.2H4.6C3,10.4 2,9 2,7.2C2,4.2 4,2 8,2Z", mid) + ellipse(6, 4.4, 2.6, 1.4, light, 'transform="rotate(-22 6 4.4)"')
            + line("M4,7.4L7,8.8M12,7.4L9,8.8", dark, 1.1) + ellipse(5.8, 9.6, 1, .7, "#fff") + ellipse(10.2, 9.6, 1, .7, "#fff"))


def helmet(c, how=""):
    """A Phantom's head on the temple's map; c: dark, colour, light, its ink's shade."""
    dark, mid, light = c
    s = ""
    if how == "ears":
        s = inked("M3.4,8C.6,7.8 .5,5.4 1,3.6L4.6,4.8ZM12.6,8C15.4,7.8 15.5,5.4 15,3.6L11.4,4.8Z", mid, INK, 1.2)
    if how == "tall":
        s = inked("M4.4,8L2.8,.9L5.8,3.6ZM11.6,8L13.2,.9L10.2,3.6Z", mid, INK, 1.2)
    s += inked("M8,2.6C11.6,2.6 13.2,4.8 13.2,8.2V13.2H2.8V8.2C2.8,4.8 4.4,2.6 8,2.6Z", mid, INK, 1.3) + path("M12.6,8.2V12.6H9V3.6C11.4,4 12.6,5.6 12.6,8.2Z", dark) + path("M3.8,7.6C4,5.4 5.4,4 7.4,3.5L7.2,7.4Z", light)
    return s + path("M4.2,8.6H11.8L11,10.6H8.9V13.2H7.1V10.6H5Z", INK, f'stroke="{INK}" stroke-width=".6" stroke-linejoin="round"')


def chu():
    return (inked("M2.8,8.6L2.6,5.4L5.4,1L7.2,3.8L10.4,.9L11.2,4.4C13.6,5.4 14.6,8 13.8,10.2C12.6,12.2 9,12.2 6,11.6C4,11.2 2.8,10.2 2.8,8.6Z", "#0848c0", "#002060", 1.1) + path("M3.6,8.4L3.6,5.8L5.4,2.8L6.8,5L9.6,2.8L9.8,5.4C7,5.8 4.8,6.8 3.6,8.4Z", "#1868ff")
            + path("M3.4,9C5,8.6 6.6,9.6 7.4,11.4C5.4,11.4 3.6,10.6 3.4,9ZM13.6,7.8C14.2,9.8 12.8,11.4 10.8,11.6C10.8,9.8 11.8,8.2 13.6,7.8Z", "#e0c818", 'stroke="#282008" stroke-width=".5"') + ellipse(6, 7.6, 1.1, .8, "#ffe000") + ellipse(9.8, 7, .9, .7, "#ffe000"))


def quill():
    """A feather to write with, 32 x 32, its point at the lower left."""
    vane = "M4.6,26.6C5.4,20.6 8.4,14.6 14.2,12.8C16.4,12.2 18.2,12.6 18.4,14.6C18.8,18.6 16.6,23 12.8,24.8C10.2,25.8 7.4,25.6 4.6,26.6Z"
    s = path(vane, "#10629c", 'stroke="#10629c" stroke-width="1.5" stroke-linejoin="round"') + path(vane, "#fff") + path("M6.6,25.4C9.8,22.8 13.4,19.2 17.8,14.2C18.4,18.4 16.4,22.6 12.6,24.2C10.6,25 8.6,24.8 6.6,25.4Z", "#acdeff")
    s += line("M9.4,24.6L12.4,20.4M12.6,23.8L15.2,18M9.4,18.6L12.6,18.4M11.6,15.4L15,15.6", "#62b4ff", .8)
    return s + line("M1.6,29.4C4.6,23.6 8.2,17.6 12.2,13.6", "#6a0018", 2.6) + line("M2.6,27.6C5.4,22.8 8.6,17.6 11.8,14.2", "#d01038", 1.1) + path("M.2,31.8L.6,28.8L3.4,28.2L2.4,30.6Z", "#000", 'stroke="#000" stroke-width=".6" stroke-linejoin="round"')


def emblem(k):
    """The sun's round sign with three waves."""
    s = circle(16, 16, 15.6, "#f0903c") + circle(16, 16, 14.6, "#f8801c")
    for y in (9.6, 16, 22.4):
        s += line(f"M7,{y + 1.2}C10,{y - 3} 13,{y + 4} 16.4,{y}S22.6,{y - .8} 25,{y - .6}", "#b42010", 3)
    return group(s + circle(23, 8.6, 3.4, "#b42010") + circle(9.2, 23.6, 3.4, "#b42010"), 0, 0, k)


def ghost_ship(rim=None):
    hull = "M1.6,15.6L4.6,14.8L6.4,16.4H20.6L22.4,15.4L21.4,20.4L19.4,22.4H7.2L4.4,19.6Z"
    sail, small = "M7.8,13.8C10.6,10.4 9.6,5.6 12,1.6C14.2,2.8 14.8,8.4 13.4,13.8Z", "M15.4,8.8C17,6.6 19.4,5.8 22.4,5.8C21.8,8.4 20,10.4 17.6,11Z"
    s = ""
    if rim:
        s = "".join(path(p, rim, f'stroke="{rim}" stroke-width="3.4" stroke-linejoin="round"') for p in (hull, sail, small)) + line("M17,10V16", rim, 3.6)
    s += line("M12,3V16M17.4,9V16", "#31314a", 1.3) + inked(hull, "#415a6c", "#31314a", 1.2) + path("M6.4,17H20.4L21.4,16.4L20.8,18.6H6.2Z", "#5a7b83") + line("M6.6,20.2H19.6", "#31415a", .8) + path("M1.2,15.2L4.4,14.6L4.2,17L2,16.8Z", "#bd945a")
    return s + inked(sail, "#73687a", "#31314a", 1.1) + path("M9.6,12.6C11.4,10 10.8,6 12.2,3.2C13,6 13.2,9.4 12.4,12.8Z", "#9c8b9c") + inked(small, "#73687a", "#31314a", 1.1)


def pad(turn, c, arrow, shade, k_=1):
    """The arrow buttons, 34 x 34: c: ink, plate, its light, its shade, the round part's edge and middle."""
    ink, plate, light, dark, edge, mid = c
    k = (4.6, 27.4)

    def shape(i, dx=0, dy=0, col=ink):
        return rect(3 + i + dx, 3 + i + dy, 26 - 2 * i, 26 - 2 * i, col, 2) + "".join(circle(x + dx, y + dy, 3.6 - i, col) for x in k for y in k)
    s = shape(0, 1.8, 1.8, shade) + shape(0) + shape(1, col=plate) + rect(4.4, 4.4, 23, 1.4, light, .6) + rect(4.4, 4.4, 1.4, 23, light, .6)
    s += "".join(circle(x, y, 2.1, light) + circle(x + .3, y + .3, 1.5, dark) + circle(x - .4, y - .4, .7, light) for x in k for y in k)
    s += circle(16, 16, 12.2, dark) + circle(16, 16, 11.4, edge) + circle(16, 16, 9.8, mid)
    return s + f'<g transform="translate({16 - 16 * k_:.2f} {16 - 16 * k_:.2f}) scale({k_})">' + turned(path("M16,8.4L23.4,16H19.4V23.4H12.6V16H8.6Z", arrow[0], f'stroke="{arrow[0]}" stroke-width=".5" stroke-linejoin="round"') + (rect(12.4, 20.4, 7.2, 3.3, arrow[1]) if len(arrow) > 1 else ""), turn, 16, 16) + "</g>"


def ph(b):
    d = {}
    label = lambda s, x0, x1, base, size, c, ink, sh: f'<g transform="translate(1 1)">{text(s, x0, x1, base, size, sh, sh, 3)}</g>' + text(s, x0, x1, base, size, c, ink, 3)
    green = "#402810 #186a18 #609460 #089400 #5c9058 #089400 #fff #08bd00 "
    d["save_on"] = recolour(b["save"], "#481000 #103110 #c03c04 #186a18 #f89c28 #52b429 #f8c040 #acd55a #f8e468 #cde673 #b83404 #186a18 #fff #08bd00")
    d["collection_on"] = recolour(b["collection"], green + "#b89040 #a4d541 #8c6444 #29a410 #7c5424 #29a410 #3090f0 #52b429 #c8d8f8 #cde673")
    chart = "#e8f080 #cde673 #ccc450 #acd55a #a89c38 #52b429 #d8dc64 #acd55a #f0f8a0 #cde673 "
    d["map_on"] = recolour(b["map"], green + chart)
    icon = b["map"][: b["map"].rindex('<g transform="translate(1 1)">')]
    d["sea"] = recolour(icon, "#e8f080 #cddef6 #ccc450 #94cdf6 #a89c38 #31a4f6 #d8dc64 #94cdf6 #f0f8a0 #e8f4ff #609460 #629462") + label("SeaChart", 2.8, 36.6, 26.6, 10, "#fff", "#412910", "#629462")
    d["sea_on"] = recolour(icon, green + chart) + label("SeaChart", 2.8, 36.6, 26.6, 10, "#08bd00", "#186a18", "#089400")
    red = lambda rim, base, y, light="#fff": fitted(back((rim, light, base, "#b4b4b4"), ("#840c10", "#f80404", "#ff5040"), False), (1.9, 2.3, 29.3, 29.9), (3, y, 29, y + 26))
    d["back_uim"], d["back_file"], d["back_opt"], d["back_view"] = red("#100808", "#948b8b", 3), red("#000", "#626262", 5), red("#000", "#948b8b", 5), red("#100808", "#948b8b", 3, "#deeef6")
    d["stow"] = path("M16,.9L20.6,6.2H11.4Z", "#412910", 'stroke="#412910" stroke-width="1.6" stroke-linejoin="round"') + path("M16,2.4L18.6,5.4H13.4Z", "#fff") + text("Put Away", 1.4, 30.6, 17.8, 9, "#fff", "#412910", 2.4)
    d["ring_lit"] = disc(24, 24, (22, "#000"), (21, "#fff"), (18, "#ffb420"), (17.2, "#ee8b00"), (12, "#ffb420"))
    d["ring_dark"] = disc(24, 24, (22, "#000"), (21, "#fff"), (18, "#292929"), (17.2, "#000"), (12, "#292929"))
    d["box_lit"] = rect(1, 1, 28, 28, "#000", 2.4) + rect(2, 2, 26, 26, "#fff", 1.6) + rect(4, 4, 22, 22, "#ffb420", 1) + rect(5, 5, 20, 20, "#ee8b00", .6)
    d["arrow_red"] = recolour(b["arrow2"], "#fff #ff1010")
    d["arrow_green"] = '<g transform="translate(16 0) scale(-1 1)">' + recolour(b["arrow"], "#fff #08bd00") + "</g>"
    d["box_x"] = rect(0, 0, 32, 32, "#100808") + line("M1.6,1.6L30.4,30.4M30.4,1.6L1.6,30.4", "#8b9c9c", 3, 'style="stroke-linecap:square"')
    d["corners"] = "".join(f'<g transform="translate({x} {y}) scale({-1 if x else 1} {-1 if y else 1})">' + path("M2,0H8V2L5.6,4H4V5.6L2,8H0V2Z", "#100808") + path("M2.4,1H7V1.6L5.2,3H3V5.2L1.6,7H1V2.4Z", "#fff") + path("M5.8,2.2L5.2,3H3V5.2L2.2,5.8V2.2Z", "#9ca49c") + "</g>" for x in (0, 22) for y in (0, 23))
    d["bag"] = (inked("M5.4,1.6H10.6L10.2,3.6C13.4,4 15.2,6 15.2,8.8C15.2,12.8 12.4,15.2 8,15.2S.8,12.8 .8,8.8C.8,6 2.6,4 5.8,3.6Z", "#fff", INK, 1.2) + path("M8,4.4C10.4,6.6 13.6,7.4 13.6,10.2C13.4,12.8 11.2,14 8,14S2.6,12.8 2.4,10.2C2.4,7.4 5.6,6.6 8,4.4Z", "#838300")
                + path("M7.8,5.4C9,7.8 11,8.4 10.6,11C10,12.6 6,12.8 4,11.6C2.8,9 6.6,8 7.8,5.4Z", "#dede00") + ellipse(5.8, 9.8, .8, 1.1, "#fff", 'transform="rotate(30 5.8 9.8)"'))
    rimmed = lambda rim, inner: heart(2, 4, 11, 10.2, "#100808") + heart(2, 3, 11, 10.1, rim) + heart(4, 5, 7, 6.3, inner)
    full = heart(3.2, 4.2, 8.6, 7.9, "#ac2929") + heart(4.1, 5, 6.8, 5.9, "#de7373") + circle(9.5, 6.4, .62, "#fff")
    d["heart_ice"], d["heart_ice_b"] = rimmed("#bdf6ff", "#9ca49c"), rimmed("#73eeff", "#00acc5")
    d["heart_ice_c"], d["heart_ice_d"], d["heart_bare"] = rimmed("#bdf6ff", "#9ca49c") + full, rimmed("#73eeff", "#00acc5") + full, full
    plate = ("#100808", "#9ca49c", "#dee6de", "#62625a", "#dee6de", "#fff")
    for n, a in (("l", 270), ("r", 90), ("u", 0), ("d", 180)):
        d["pad_" + n], d["pad_off_" + n] = pad(a, plate, ("#100808",), "#392931"), pad(a, plate, ("#9ca49c",), "#392931")
    for i in range(10):
        d[f"go{i}"], d[f"rd{i}"] = digit(i, "#d5ac18", "#412910", 12.1, 11), digit(i, "#ff1010", "#5a0000", 12.1, 11)
        d[f"su{i}"], d[f"id{i}"] = digit(i, "#fff", "#4a3918", 12.1, 11), digit(i, "#fff", "#6a3918", 12.1, 11)
        d[f"ru{i}"] = text(str(i), 3 if i == 1 else 2.4, 8 if i == 1 else 8.6, 13.4, 13.2, "#203118", "#fff", 2.4, bold=.9)
    d["go_plus"], d["go_minus"] = sign(True, "#d5ac18", "#412910"), sign(False, "#fff", "#412910")
    d["id_times"] = recolour(b["times"], "#402810 #6a3918")
    for n, c, k in (("colon_r", "#e65a5a", "#830000"), ("colon_g", "#20ff00", "#004100")):
        d[n] = rect(3, 0, 4, 8, k, .8) + rect(4, 1, 2, 2, c, .5) + rect(4, 5, 2, 2, c, .5)
    for n, c in (("sand_s", "#d5ac18"), ("sand_s_off", "#b4b4b4")):
        d[n] = (inked("M3.8,.8H11.2V4.6L8.9,8L11.2,11.4V15.2H3.8V11.4L6.1,8L3.8,4.6Z", "#fff", "#412910", 1.5) + path("M5.2,3H9.8V4.2L7.5,7.4L5.2,4.2ZM7.5,9L9.8,12V13.6H5.2V12Z", c))
    d["con_o.1"] = d["con_w"] = console("#fff", "#948b8b")
    for n, c in (("con_o.0", "#ff8b08"), ("con_y.0", "#ffe65a")):
        d[n] = rect(0, 1, 7, 4, c, .4)
    d["lamp_o"] = disc(8, 8, (7.9, "#521800"), (6.9, "#e67300"), (6, "#ee8b00"), (4.6, "#ffa814"), (3.2, "#ffc828"), (1.8, "#ffe65a"))
    d["lamp_g"] = disc(8, 8, (7.9, "#103110"), (6.9, "#089400"), (6, "#29a410"), (4.6, "#52b429"), (3.2, "#7bc541"), (1.8, "#cde673"))
    d["stop"] = button("Stop", 5, 27.2, ("#ee3939", "#ac0000", "#f67373", "#412900", "#fff"), 13.4, 10)
    brown = ("#412900", "#6a6aac", "#fff")
    blue = ("#204ad5", "#5294de", "#acf6f6")
    word = lambda s, x0, x1, c, size=10: label(s, x0, x1, 26.8, size, c[2], c[0], c[1])
    for on, c in (("", brown), ("_on", blue)):
        lid, gold, shine = (("#204131", "#4a625a"), "#c5a420", "#ffff20") if not on else (("#3983e6", "#319cff"), "#52b4ee", "#8bdee6")
        d["salvage" + on] = (inked("M14.4,2.2L29.6,8.4V18.6L16,12.8Z", lid[1], c[0], 1.4) + path("M16.2,4.6L28,9.6V16.4L17,11.8Z", lid[0]) + inked("M8.4,18.6C10.6,13.6 14.8,11.6 18.4,12.4C22.6,11.8 26.6,14.6 28.4,18.6V22H8.4Z", gold, c[0], 1.4)
                             + "".join(circle(x, y, 1.5, shine, f'stroke="{gold}" stroke-width=".4"') for x, y in ((12.4, 17), (15.6, 14.8), (19.2, 14.4), (17, 17.6), (22.4, 16.2), (25.4, 17.6), (20.8, 18.8))) + word("Salvage", 7.4, 33.4, c, 9.6))
        body, belly, fin, stripe = ("#6a9ca4", "#cdcdd5", "#ac9494", "#107394") if not on else ("#52b4ee", "#8bdee6", "#3983e6", "#319cff")
        d["fish_l" + on] = (inked("M27.4,11.4L33.6,6.6L32.4,11.4L34,16.2ZM14,7.6L18.4,5.6L22,8.4ZM17.4,15.4L20.4,18.4L21.8,15Z", fin, c[0], 1.3) + inked("M5.8,12C9.6,7.6 15.6,6.6 20.6,8.2C24,9.2 26.6,10.6 29.2,11.4C25.8,14 21.8,16 17,16.2C12.2,16.4 8.4,15 5.8,12Z", belly, c[0], 1.4)
                          + path("M6.6,11.8C10,8.4 15.6,7.4 20.4,8.9C23.6,9.9 26,11 28,11.5C22.6,12.4 14,12.4 6.6,11.8Z", stripe) + line("M11,10.2C15,9 20,9.4 24,11", body, 1.1) + circle(9.8, 11.4, 1.1, "#fff") + circle(9.7, 11.5, .55, c[0]) + word("Fish", 11.6, 27.6, c, 11))
        slab, side, bar, pin = ("#524a39", "#736a5a", "#5a5241", "#ac947b") if not on else ("#3983e6", "#5294de", "#319cff", "#8bdee6")
        d["slate" + on] = (inked("M8.6,8.4H31.4V25H8.6Z", side, c[0], 1.4) + rect(11, 9.6, 18, 14, slab, .6) + inked("M7,4.6H33V8.8H7Z", c[2], c[0], 1.4) + rect(8, 6.6, 24, 1.6, pin) + inked("M17.4,3.8H22.6V9.8H17.4Z", pin, c[0], 1.1) + rect(18.8, 5.2, 2.4, 3.2, bar, .4) + word("Slate", 9.4, 30.4, c, 10.6))
    d["glass"] = ('<clipPath id="gl"><path d="M13,24V22A18.5,18.5 0 0 1 50,22V24Z"/></clipPath><g clip-path="url(#gl)">' + circle(31.5, 22, 18.5, "#c5e6d5") + circle(31.5, 24.6, 16.4, "#eef6f6") + rect(12, 15.6, 40, 1, "#deeee6") + rect(12, 17.6, 40, 1, "#deeee6")
                  + path("M31.5,7L23,14.4H27V18.4H36V14.4H40Z", "#7b949c", 'stroke="#7b949c" stroke-width=".5" stroke-linejoin="round"') + rect(12, 19.4, 40, 5, "#83a4a4") + "".join(rect(x, y, 1, 1, "#deeee6", .2) for x, y in ((21, 21), (23, 22), (25, 21), (37, 21), (39, 22), (41, 21))) + "</g>")
    stone = lambda x, y, w, h, c: rupee(x, y, w, h, c, "#206229", None)
    leaf = ("#419441", "#52ac4a", "#8bcd8b", "#a4e6a4")
    d["ru_gem"] = stone(10.4, 6.4, 12.2, 19.2, leaf)
    d["su_gem"] = stone(3.4, .8, 9.4, 13.8, leaf) + path("M3.4,0L4,2.2L6.2,2.8L4,3.4L3.4,5.6L2.8,3.4L.6,2.8L2.8,2.2Z", "#fff")
    # the maps
    d["m_skull"] = dark_skull("#b4bd00", "#e6ff00", "up")
    d["m_helm"] = (inked("M8,2.8C11.6,2.8 13.4,5 13.4,8.4C13.4,11.8 11.4,14.2 8,14.2S2.6,11.8 2.6,8.4C2.6,5 4.4,2.8 8,2.8Z", "#e0c818", INK, 1.2) + path("M8,3.4C11,3.4 12.8,5.4 12.8,8.2V10.4L10.2,8.2L9.6,5.8H6.4L5.8,8.2L3.2,10.4V8.2C3.2,5.4 5,3.4 8,3.4Z", "#0c60ff") + path("M7.1,3.4H8.9L8.6,9.2H7.4Z", "#ffe000") + line("M4.4,11.6C6.4,12.8 9.6,12.8 11.6,11.6", "#a49c29", .8))
    d["m_orb"] = disc(4, 4, (3.9, "#c5a4ff"), (2.7, "#dea4ff"), (1.3, "#f6c4ff"))
    d["m_goron"] = (path("M7,1.2H9L9.4,4H6.6Z", "#4a4a20", 'stroke="#000" stroke-width=".9" stroke-linejoin="round"') + inked("M8,3.6C11.8,3.6 13.4,6 13.4,9.4C13.4,12.6 11.4,14.2 8,14.2S2.6,12.6 2.6,9.4C2.6,6 4.2,3.6 8,3.6Z", "#ffa808", INK, 1.2) + ellipse(6.4, 5.6, 2.6, 1.1, "#ffe850")
                    + ellipse(5.6, 8.2, .9, 1.1, INK) + ellipse(10.4, 8.2, .9, 1.1, INK) + path("M4,11C6,10 10,10 12,11C11.4,13 9.8,13.6 8,13.6S4.6,13 4,11Z", "#f01000") + line("M4.6,11.6C6.6,12 9.4,12 11.4,11.6", "#7c0800", .6))
    d["m_drop"] = path("M4,1.2L5.7,3.8C5.8,5.6 5.2,6.8 4,6.8S2.2,5.6 2.3,3.8Z", "#3120bd", 'stroke="#000" stroke-width=".7" stroke-linejoin="round"') + path("M3.8,2.2L4.6,4L3.6,5.2L2.9,4Z", "#c878ec") + circle(3.6, 3.8, .45, "#fff")
    d["m_ice"] = path("M2.4,.6L3.8,2V6.4H1.2V2ZM6.2,2L7.4,3V6.4H4.8V3Z", "#208bde", 'stroke="#083860" stroke-width=".5" stroke-linejoin="round"') + path("M2.2,1.2L2.6,2.4V5.8H1.7V2.2ZM6,2.6L6.3,3.4V5.8H5.3V3.2Z", "#c8ecff")
    d["chu0.0"] = chu()
    for i, c in enumerate(("#ff0000", "#ff8b08", "#ffde00", "#ffee83")):
        d[f"chu{i}.1"] = path("M.6,3.4C.8,.8 7,.8 7.2,3.4C7,5.8 5.4,7.7 3.9,7.8C2.4,7.7 .8,5.8 .6,3.4Z", c)
    for i, c in enumerate((("#b44ad5", "#e683ee", "#f6c0ff"), ("#de6ade", "#eea0f8", "#f8d4ff"), ("#e683ee", "#f0b4ff", "#f8dcff"))):
        d[f"jelly{i}"] = jelly(c)
    point = lambda p, dx, dy: (path(p, "#393129", f'transform="translate({dx} {dy})" stroke="#393129" stroke-width="1.4" stroke-linejoin="round"') + inked(p, "#fff", "#100808", 1.4))
    d["point_a"] = point("M6.9,6.9L27,16L15.4,27.4Z", .4, 1.8) + path("M8.6,8.8L15.6,25.6L16.6,24.6L10,8.8Z", "#d5dee6")
    d["point_b"] = point("M15.4,4.8L27,16L6.9,25.2Z", .4, 1.8) + path("M8.4,24.2L15,5.8L16,7L10,23.4Z", "#d5dee6")
    d["m_cone"] = cone("#ffee10")
    d["quill"] = quill()
    for i, c in enumerate(("#0039c5", "#00b4ff", "#c8f8ff"), 1):
        d[f"quill{i}.1"] = circle(4, 4, 3.8, c)
    d["emblem"], d["emblem_s"] = emblem(1), emblem(.5)
    d["ghost_ship"], d["ghost_ship_b"], d["ghost_ship_c"] = ghost_ship(), ghost_ship("#fff"), ghost_ship("#fff010")
    d["m_ruin"] = circle(8, 8, 7.8, "#0098f0") + circle(8, 8, 6.9, "#38b4f4") + "".join(circle(x, y, 2.5, "#48b0e4", 'stroke="#000094" stroke-width="1.4"') + circle(x, y, .8, "#000094") for x, y in ((8, 4.6), (4.6, 10), (11.4, 10))) + circle(8, 8.4, 1.2, "#000094")
    d["m_frog"] = (inked("M3.2,6C2.6,3.8 4.4,3 5.6,3.4L7.4,4.4L9.2,3.4C10.6,3 12.2,3.8 11.8,6L12.4,8.6C12.2,11.4 10.4,12.4 7.5,12.4S2.8,11.4 2.6,8.6Z", "#ffe808", INK, 1.1) + path("M3.2,8.4C5.4,7.4 9.6,7.4 11.8,8.4C11.4,10.6 9.6,10.8 7.5,10.8S3.6,10.6 3.2,8.4Z", "#a4009c") + path("M4.4,9.4C6,8.8 9,8.8 10.6,9.4C9.6,10.4 5.4,10.4 4.4,9.4Z", "#f040e0") + circle(5.2, 5, .8, INK) + circle(9.8, 5, .8, INK))
    d["dg_dome"] = path("M6.8,.8H9.2V4H6.8Z", "#835229", 'stroke="#000" stroke-width="1"') + helmet(("#315a73", "#4a83ac", "#a0d0e4"))
    d["dg_eye"] = (inked("M8,2.6C11.6,2.6 14.6,.8 15,1.2C15.6,4 14.4,6.6 12.6,8C11.6,9 10.4,9.8 9.4,10.2V12L12.2,11.6V13.4L9.4,14.2V15.4H6.6V10.2C5.6,9.8 4.4,9 3.4,8C1.6,6.6 .4,4 1,1.2C1.4,.8 4.4,2.6 8,2.6Z", "#d8d058", INK, 1.2) + path("M2,2.4C4.4,3.6 11.6,3.6 14,2.4C13.6,3.6 11,4 8,4S2.4,3.6 2,2.4Z", "#fff8a4")
                    + path("M3.4,6C5.4,3.8 10.6,3.8 12.6,6C10.6,8.6 5.4,8.6 3.4,6Z", "#624194") + circle(8, 6, 1.9, "#8b62e6") + circle(8, 6, 1.2, "#bd4a52"))
    d["dg_gate"] = rect(3, 0, 10, 8, INK, .6) + path("M3.8,.8L5.8,2H10.2L12.2,.8V7.2H3.8Z", "#c4b844") + rect(5, 2.6, 6, 4, "#8b62e6", .8) + rect(6.6, 3.2, 2.8, 2.6, "#833131", .4)
    d["dg_skull_a"], d["dg_skull_b"], d["dg_skull_c"] = (dark_skull("#830000", "#ff1010", h) for h in ("spike", "side", "spike side"))
    d["dg_bolt"] = path("M9.6,.6L4.8,4.8H7.4L5.4,8.6L11.6,3.8H8.8L11.4,.6Z", "#7850c0", 'stroke="#7850c0" stroke-width=".7" stroke-linejoin="round"') + line("M9.4,1.4L6.4,4.2H8.6L7,7", "#a880f8", .7)
    d["dg_red"], d["dg_gold"] = helmet(("#ac5239", "#ff736a", "#ffb4a8"), "tall"), helmet(("#7b6a20", "#c4b448", "#ffffa4"), "ears")
    d["dg_sun"] = disc(4, 4, (3.9, "#f6ac00"), (3, "#ffee00"), (1.8, "#ffffa4"))
    d["m_stone"] = (inked("M8.5,2.6C11,2.6 12.4,5 12.4,8.4S11.4,14.4 8.5,14.4S4.6,11.8 4.6,8.4S6,2.6 8.5,2.6Z", "#52524a", INK, 1.2) + path("M6.4,8H10.6V12.6C9.6,13.6 7.4,13.6 6.4,12.6Z", "#7b7b5a") + line("M6.6,6.8C7.4,6 9.6,6 10.4,6.8M8.5,8.6V12.6", "#c8bc50", .9) + circle(8.5, 4.6, 1, "#30d8c8", f'stroke="{INK}" stroke-width=".4"'))
    d["m_poe"] = (inked("M3,8C2.4,4.6 5,2.4 8,2.4C10,2.4 11.4,1.6 12.6,.9C12.4,2.6 12.8,3.4 13.2,4.6C13.8,6 13.6,7.4 13,8.4L12.6,12.4C11.6,14.4 10,15.2 8,15.2S4.4,14.4 3.4,12.4Z", "#4840a0", INK, 1.2) + path("M4,9.4C4.4,7.4 6,6.8 8,6.8S11.6,7.4 12,9.4C12.2,12.6 10.6,14.4 8,14.4S3.8,12.6 4,9.4Z", "#d8d474")
                  + ellipse(6, 10, 1.4, 1, INK) + ellipse(10, 10, 1.4, 1, INK) + circle(6, 10, .55, "#ff4020") + circle(10, 10, .55, "#ff4020") + path("M4.4,6.4C5.4,4.4 7.4,3.6 9.6,3.6C8.4,4.6 6.4,5.2 4.4,6.4Z", "#6c64c8") + line("M6,13.2C7.2,12.6 8.8,12.6 10,13.2", INK, .7))
    d["m_owl"] = rect(3, 4, 10, 10, INK, .8) + rect(4, 5, 8, 8, "#c8c098", .5) + path("M4,13V11L6,10.4L8,11.6L10,10.4L12,11V13Z", "#183952") + circle(6, 7.2, 1.3, "#6a7352") + circle(10, 7.2, 1.3, "#6a7352") + circle(6, 7.2, .6, INK) + circle(10, 7.2, .6, INK) + path("M7.2,8.6H8.8L8,10Z", "#7b7329")
    return d


def swirl(c, a, shadow=None):
    dark, mid, light = c
    s = circle(8, 8, 7.8, dark) + circle(7.8, 7.7, 7, mid) + turned(ellipse(7, 5.6, 4.6, 2.8, light, 'opacity=".55"') + line("M8.4,2.4C12.4,3 13.6,8 10.6,10.4C7.8,12.4 4.4,10.2 5.2,7.4C6,5.4 8.8,5.8 8.8,7.6", "#000", 1.2), a, 8, 8)
    return (circle(8, 10, 7.8, shadow) if shadow else "") + s


def st(b, parts):
    d = {}
    lit = "#000 #295a00 #fff #c5ff73 #702c18 #295a00 "
    d["save_on"] = recolour(b["save"], "#000 #295a00 #fff #c5ff73 #285430 #4a7b41 #049444 #73a462 #24b868 #94c583 #b05c08 #9ce600 #d8f0dc #deff7b #b8d4c4 #c5f652 #607c70 #73d500 #90b0a0 #9ce600")
    d["railmap_on"] = recolour(b["railmap"], lit + "#80988c #9ce600 #d8f0dc #deff7b #285830 #4a7b41 #f0a80c #c5f652")
    d["collection_on"] = recolour(b["collection"], lit + "#f0a408 #318b00 #b05c08 #315a00 #089850 #528308 #50d890 #73a462 #f8c820 #3c9c10 #402808 #295a00 #fff8d0 #94c583 #20b070 #73a462 #d8f8e8 #c5f652")
    d["map_on"] = recolour(b["map"], lit + "#f88414 #52c500 #a8a8a8 #94c583 #f8dc80 #9ce600 #f8c838 #73d500 #b85410 #528308")
    d["map_red"] = recolour(b["map"], "#000 #bd0000 #fff #ffffc5 #702c18 #de3110 #f88414 #ff7b00 #a8a8a8 #eeac83 #f8dc80 #ffa410 #f8c838 #ffbd18 #b85410 #de4a20")
    d["railmap_2"] = b["railmap"]
    d["railmap_2_on"] = recolour(b["railmap"], "#000 #7ba400 #702c18 #523910 #80988c #bdc58b #d8f0dc #eeffde #285830 #94a431 #f0a80c #f6d500")
    d["ring_lit"] = "".join(ellipse(22.5, 22, r + .5, r, c) for r, c in ((18, "#000"), (17, "#fff"), (14.4, "#ffff73"), (13.6, "#ffb400"), (6.2, "#ff7b00"))) + rect(24, -2, 12, 50, "#000", 0, 'data-cut="1"') + rect(-2, 24, 50, 12, "#000", 0, 'data-cut="1"')
    d["ring_away"] = disc(23, 23, (22.8, "#101010"), (21.8, "#fff"), (18.4, "#ffc500"), (17.9, "#b45218"), (12, "#6a3129"))
    heart_ = parts["heart"]
    teal = ("#009c8c", "#04bcac", "#34f0e8")
    s = heart(.9, 2.6, 14.2, 12.6, "#000") + heart(1.9, 3.5, 12.2, 10.6, teal[0]) + heart(2.3, 3.8, 10.6, 9, teal[1]) + heart(2.7, 4.2, 8.4, 7, teal[2]) + ellipse(5, 6, 1.4, 1, "#fff", 'transform="rotate(-30 5 6)"')
    d["train_full"], d["train_none"] = s, heart(.9, 2.6, 14.2, 12.6, "#000") + heart(1.8, 3.4, 12.4, 10.8, "#fff") + heart(3.5, 4.9, 9, 7.8, "#626262") + heart(4.2, 5.5, 7.6, 6.5, "#393941")
    d["gem"] = f'<g transform="translate(.9 .7)">{rupee(3.4, .4, 9, 14.8, ("#292931",) * 4, "#292931", None)}</g>' + rupee(3.4, .4, 9, 14.8, ("#08ac00", "#20cd00", "#8bff39", "#c0ff80"), "#fff", None)
    d["tri"] = path("M1.8,.8H18.4L10.8,14.6Z", "#000", 'transform="translate(2.4 .6)" stroke="#000" stroke-width="1.2" stroke-linejoin="round"') + path("M1.8,.8H18.4L10.8,14.6Z", "#ffa418", 'stroke="#ffa418" stroke-width="1.2" stroke-linejoin="round"') + rect(1.4, .2, 17.4, 1.9, "#ffbd20", .8)
    for i in range(10):
        d[f"go{i}"], d[f"cs{i}"] = digit(i, "#ffbd20", "#000", 12.2, 12), digit(i, "#fff", "#004100", 12.2, 12)
        d[f"ma{i}"] = digit(i, "#9cc59c", "#000", 12.1, 11)
        x0, x1 = (5.4, 11) if i == 1 else (4.8, 12)
        d[f"cb{i}"] = f'<g transform="translate(1 1)">{text(str(i), x0, x1, 13, 13.4, "#000", "#000", 3)}</g>' + text(str(i), x0, x1, 13, 13.4, "#fff", "#000", 3, bold=1)
    for n, p, c, k in (("plus", 1, "#fff", "#292931"), ("minus", 0, "#fff", "#292931"), ("plus_g", 1, "#94e600", "#000"), ("minus_g", 0, "#94e600", "#000"), ("plus_o", 1, "#ffbd20", "#000"), ("minus_o", 0, "#ffbd20", "#000")):
        d[n] = sign(p, c, k)
    d["con_w"] = console("#fff", "#7b7b7b")
    d["con_y.0"], d["con_o.0"] = (rect(0, 1, 7, 4, c, .4) for c in ("#ffbd20", "#ff8310"))
    d["cs_slash"] = line("M2.4,13.6L13.6,2.4", "#004100", 3.6) + line("M2.4,13.6L13.6,2.4", "#fff", 1.7)
    x = "M4.6,5.6L10.4,11.4M10.4,5.6L4.6,11.4"
    d["cs_times"] = line(x, "#000", 4.8, 'transform="translate(1 1)"') + line(x, "#000", 4.8) + line(x, "#fff", 2.5)
    plate = ("#000", "#9c9c9c", "#cdcdcd", "#737373", "#cdcdcd", "#fff")
    grey = ("#838383", "#949494", "#bdbdbd", "#6a6a6a", "#bdbdbd", "#fff")
    st_pad = lambda a, c, arrow, shade: fitted(pad(a, c, arrow, shade, .8), (1, 1, 31, 31), (0, 0, 32, 32))
    for n, a in (("u", 0), ("d", 180), ("r", 90), ("l", 270)):
        d["pad_" + n], d["pad_on_" + n], d["pad_off_" + n] = st_pad(a, plate, ("#00837b", "#00deac"), "#000"), st_pad(a, plate, ("#ff8b00", "#ffe600"), "#000"), st_pad(a, grey, ("#626262", "#b4b4b4"), "none")
    # someone to speak to: the round button and who is there
    for n, c in (("call", ("#00a483", "#00c59c", "#000", "#006a73")), ("call_on", ("#ee7300", "#ffb400", "#ac2008", "#d55200"))):
        s = disc(16, 16, (12.9, c[0]), (11.4, "#fff"), (10.4, c[1]), (9, "#fff"), (8, c[1]))
        s = (circle(16, 18, 12.9, "#000") + circle(16, 17, 12.9, c[3]) if n == "call" else "") + s
        word = text("Call", 5.2, 26.8, 19.8, 11.6, "#fff", c[2], 3)
        d[n + ".0"], d[n + ".1"], d[n + ".3"], d[n + ".5"] = group(word, -4, -8), group(word, -20, -8), s, group(s, 0, -23)  # the word in two pieces, half the button, its lower edge
    pink, yellow, mint = ("#e6315a", "#ff6a9c", "#ffc0e0"), ("#ff9800", "#ffe000", "#ffff90"), ("#00a08c", "#10d8b0", "#90ffe0")
    d["swirl_y"] = swirl(yellow, 0)
    for i in range(4):
        d[f"swirl_{i}.0"], d[f"swirl_{i}.1"] = swirl(pink, -45 * i), swirl(("#b42000", "#d53100", "#ff6200"), -45 * i)
        d[f"swirl_m{i}.0"], d[f"swirl_m{i}.1"] = swirl(("#008c7c", "#00dcac", "#50ffd0"), -45 * i), swirl(("#418362", "#83de08", "#18e6ac"), -45 * i)
    d["swirl_r"] = swirl(("#de0831", "#ff4a83", "#ffa8d8"), 0)
    # the rings that spread from the button that is called, a quarter of each, and its darker word
    dim = text("Call", 5.2, 26.8, 19.8, 11.6, "#fff", "#315a41", 3)
    d["ring_a.0"], d["ring_a.1"] = group(dim, -4, -8), group(dim, -20, -8)
    arc = lambda p, w: line(p, "#00a483", w, 'style="stroke-linecap:butt"')
    d["ring_a.5"], d["ring_b.5"] = arc("M1.2,16.6C.2,8 5,1.2 12,1.2C13.6,1.2 15.2,1.4 16.6,1.9", 3), arc("M1.2,16C1.2,7.8 7.8,1.2 16,1.2", 2.4)
    d["ring_c.3"], d["ring_c.5"], d["ring_c.9"] = rect(0, -1, 2, 10, "#00a483"), rect(-1, 0, 10, 2, "#00a483"), arc("M1,17C1,8.2 8.2,1 17,1", 2)
    d["ring_d.7"], d["ring_d.8"], d["ring_d.9"] = rect(0, -1, 1, 10, "#00a483"), rect(-1, 0, 10, 1, "#00a483"), arc("M.9,16A19.5,19.5 0 0 1 16,.9", 1)
    # the feather that draws the way
    pen = (path("M4.2,20.6L5,17.4C8.6,11.6 13,6.6 18.6,4.8C22.6,3.8 26.4,5.6 26.4,9.2C26.4,12.8 23.4,15 19.6,15.2C15.4,17.8 9.8,19.4 6.4,19.8Z", "#e6decd", 'stroke="#311800" stroke-width="1.1" stroke-linejoin="round"') + path("M7,17.8C11,12.6 15.4,7 20,5.8C23.4,5.4 25,8 24.2,10.4C23.2,13 20.6,13.4 18.4,13.6C14.6,15.8 10.6,17.4 7,17.8Z", "#fff")
           + line("M5.6,18.2C8.4,13.6 12.4,8.6 17,6", "#cd8b00", 1.9) + line("M21,11.4C22.6,10.8 22.6,8.2 20.6,8C18.6,7.8 17.6,10 18.8,12", "#ac9473", .9) + path("M4,21.4L5,17.8L7.4,19.2L6,21.2Z", "#311800"))
    d["pen_0.0"], d["pen_0.1"] = pen, group(pen, 0, -16)
    d["pen_0.2"] = path("M0,13.6C4,12 8,9.6 12,7.2C16,4.6 23.6,4.4 23.8,8.4C24,12.2 20,13.8 14,13.6C9,13.4 4,13.8 0,13.6Z", "#311800")
    for i, (a_, b_) in enumerate((("#6231f6", "#8352ff"), ("#8352ff", "#bdacff"), ("#bdacff", "#fff"))):
        d[f"pen_{i}.3"] = circle(4, 4, 4, a_) + circle(4, 4, 2.3, b_)
    for i in range(10):
        d[f"sh{i}"] = text(str(i), 5 if i == 1 else 4.4, 10 if i == 1 else 12.8, 14.4, 14, "#fff", "#292931", 2.6, bold=.8)
    up = "M8,1.6L14.4,13.4C10.6,11.6 5.4,11.6 1.6,13.4Z"
    d["up_y"], d["up_g"] = inked(up, "#ffd030", INK, 1) + path("M8,3L10.4,7.6H5.6Z", "#ff9800"), inked(up, "#7bde00", "#181818", 1) + path("M8,3L10.4,7.6H5.6Z", "#54b400")
    steel = ("#626262", "#a4a4a4", "#e6e6e6")
    phantom_ = lambda c, eye: (inked("M3.6,6.2C1.2,5.8 .7,3 1,.8L3.4,3.4L5,4.4ZM12.4,6.2C14.8,5.8 15.3,3 15,.8L12.6,3.4L11,4.4Z", c[2], INK, 1.1) + inked("M8,2.6C11.6,2.6 13,4.8 13,8V13.6H3V8C3,4.8 4.4,2.6 8,2.6Z", c[1], INK, 1.3)
                               + path("M12.4,8V13H9V3.6C11.2,4 12.4,5.4 12.4,8Z", c[0]) + path("M3.9,7.4C4,5.2 5.4,3.9 7.4,3.5L7.2,7.2Z", c[2]) + path("M3.9,8.2H12.1V10.6H9V13.6H7V10.6H3.9Z", INK) + rect(4.6, 8.8, 2, 1.2, eye, .3) + rect(9.4, 8.8, 2, 1.2, eye, .3))
    d["who_link"], d["who_phantom"], d["who_zelda"] = group(link(("#50a818", "#d5ff20")), 0, 0), phantom_(steel, "#ff4a7c"), group(zelda(), -.4, 0)
    two = lambda s, c: recolour(s, c)
    halo = lambda p, sh="#181818": path(p, sh, f'transform="translate(0 1)" stroke="{sh}" stroke-width="1" stroke-linejoin="round"') + path(p, "#fff", 'stroke="#fff" stroke-width="1" stroke-linejoin="round"')
    green, lime = "#207b00", "#7bde00"
    d["face_link"] = (halo("M1.4,16.4L4.4,14.4C5,8.6 9.4,5.2 15.6,5.2S26.2,8.8 26.8,14.6L28.8,16.8L26.4,21.8C24.4,26.4 20.6,29 15.6,29S6.2,26.4 4.4,21.6Z") + inked("M5.4,15C6,9.6 10,6.4 15.8,6.4C22,6.4 25.8,10 26.2,15.6C22,11.8 10,11.6 5.4,15Z", lime, green, 1.2) + path("M9,10.2C12,7.8 18.6,7.4 22,9.8C18.4,9.2 13,9.2 9,10.2Z", "#d8ff70")
                      + line("M5,15.4C5,22.6 9,27.4 15.6,27.4S26.4,22.6 26.4,15.8M5,17L2.8,17.4L4.8,20.4M26.4,17L28.2,17.4L26.2,20.4", green, 1.2) + path("M6.4,15.6C9,17 12.8,16.4 15.4,13.4C18,16.4 22.4,17 25,15.6C22.6,12.6 9.4,12.4 6.4,15.6Z", "#bdf600", f'stroke="{green}" stroke-width=".9" stroke-linejoin="round"')
                      + ellipse(10.6, 20, 1.9, 2.8, green) + ellipse(20.8, 20, 1.9, 2.8, green) + circle(10, 18.8, .7, "#fff") + circle(20.2, 18.8, .7, "#fff") + line("M13.8,24.6H17.6", green, .9))
    d["face_phantom"] = (halo("M6.4,12.4C2.6,10.4 1.8,6.4 3.4,3L7.6,8.6L11,7H21L24.4,8.6L28.6,3C30.2,6.4 29.4,10.4 25.6,12.4L26.2,25C24.6,27.6 20.4,28.6 16,28.6S7.4,27.6 5.8,25Z", "#000") + inked("M6.8,11.8C3.6,10 3,6.8 4,4.4L8,10ZM25.2,11.8C28.4,10 29,6.8 28,4.4L24,10Z", "#b4b4b4", "#626262", .9)
                         + inked("M16,7.6C22.6,7.6 25.2,11 25.2,16.6V24.6C23,26.8 20,27.4 16,27.4S9,26.8 6.8,24.6V16.6C6.8,11 9.4,7.6 16,7.6Z", "#8b8b8b", "#626262", 1.1) + path("M8.6,14C9.4,10.8 12,9.2 15.2,9V14.4Z", "#b4b4b4") + path("M8,17H24L22.6,21.4H18V27.4H14V21.4H9.4Z", "#000") + rect(9.8, 18, 4, 2, "#ff6a9c", .8) + rect(18.2, 18, 4, 2, "#ff6a9c", .8) + line("M9.8,13.4C11,12 12.6,12 13.6,13.4M18.4,13.4C19.4,12 21,12 22.2,13.4", "#fff", 1.2))
    rose, blush = "#c5295a", "#ff6a9c"
    d["face_zelda"] = (halo("M3.4,17C2.4,9.6 7.6,5.2 16,5.2S29.6,9.6 28.6,17L29.4,24.4L26.4,28.6H5.6L2.6,24.4Z", "#000") + inked("M4.6,17C4,10.2 8.6,6.4 16,6.4S28,10.2 27.4,17L28,24L25.4,27.4H6.6L4,24Z", blush, rose, 1.1) + path("M8,17.4C8,13 11,11.4 16,11.4S24,13 24,17.4C24,23.4 21,26.2 16,26.2S8,23.4 8,17.4Z", "#fff", f'stroke="{rose}" stroke-width=".9"')
                       + path("M7,17C7,12 10.6,10 16,10S25,12 25,17C22.4,16.4 19.6,14.8 17,12.4C14,15.4 10.6,16.8 7,17Z", "#ffa4d5", f'stroke="{rose}" stroke-width=".8" stroke-linejoin="round"') + line("M6.4,11.6C10,8.6 22,8.6 25.6,11.6", rose, 1.2) + ellipse(16, 9.4, 1.6, 2.2, "#e6315a", 'stroke="#fff" stroke-width=".6"')
                       + ellipse(12.2, 19.6, 1.6, 2.3, rose) + ellipse(19.8, 19.6, 1.6, 2.3, rose) + circle(11.7, 18.7, .6, "#fff") + circle(19.3, 18.7, .6, "#fff") + line("M14.4,23.6C15.4,24.2 16.6,24.2 17.6,23.6", "#e6315a", .8))
    # what the train carries
    d["c_ice"] = path("M3.4,15.6L1.4,13.4L2,9L5,7.4L6.4,3.8L10,3.8L13.4,8L15.6,13V15.6Z", "#292931", 'transform="translate(.3 .3)"') + path("M1,15.4L.6,12L2.4,9L4.6,7.8L6,4.2L9.6,4L12.4,8L14.6,13L13.4,15.4Z", "#2962c5") + path("M1.4,14.6L1.4,11.8L4.8,8.6L6.4,4.8L8.8,5.4L8,14.6Z", "#4aa4ff") + path("M2,11.8L4.8,9.4V13L2.2,14ZM6.6,5.2L8.4,5.8L7.4,9.4L5.8,8.6Z", "#fff") + path("M8,9.4L10,6.4L11,10L9.4,14.6H8Z", "#94e6ff")
    logs = "".join(rect(x, y, 7.4, 4.8, "#523900", 1) + rect(x + .8, y + .8, 5.6, 3.3, "#cdbd83", .8) + rect(x + 2, y + 1.4, 2.4, 1.8, "#9c8b5a", .7) for x, y in ((.6, 10.6), (7.4, 10.6), (3.6, 5.8)))
    d["c_wood"] = path("M10,5.6L14,7.4L15.8,11L15.6,15.6H8Z", "#000") + path("M10.6,6.4L13.4,7.8L14.8,11H11Z", "#73624a") + logs + path("M11,6C11.4,3.8 13,3.2 14.4,3.4C14.2,5 13,6 11,6Z", "#318b00")
    bar = lambda x, y, w: rect(x, y, w, 5, "#000", .5) + rect(x + .9, y + .8, w - 1.8, 3.2, "#525252", .3) + rect(x + .9, y + .8, w - 1.8, 1.1, "#7b948b", .3)
    d["c_iron"] = path("M9,5.4H13L15.8,8.4V15.8H4Z", "#000") + bar(.4, 10.6, 6.6) + bar(6.8, 10.6, 8.6) + bar(2.6, 5.6, 7) + path("M9.8,6.4H12.6L14.6,9V10H9.8Z", "#525252")
    d["c_fish"] = (inked("M.9,6.4C2.4,6 3.4,6.4 4,7.4C5.6,4.6 6.4,1.6 9.4,1C11.4,2.8 12.4,5 12.6,7.4L15.2,7L15,9.8C13.8,13 11,14.6 7.4,14.4C4,14.2 1.6,12 .9,6.4Z", "#4aa4ff", "#292931", 1.2) + path("M8.4,2.4C10.2,3 11.6,5.6 11.6,8.6C10.4,9.8 9.2,8.8 8.8,7Z", "#8bff39") + path("M2,8.6C4.4,10.6 8.6,11.4 13.4,10.6C11.8,12.8 9.8,13.6 7.4,13.4C4.6,13.2 2.8,11.4 2,8.6Z", "#fff")
                   + path("M6,10.8L8.6,11.4L7.4,13.6L5.6,12.8Z", "#8bff39") + circle(6.8, 5.6, 1.6, "#ff7b08", 'stroke="#292931" stroke-width=".7"') + circle(6.8, 5.6, .6, "#292931"))
    d["c_hen"] = (path("M8,1H11.6L11,4H8.4Z", "#cd4a00") + inked("M7.6,3.4C11,3 13.2,6 13.4,9.4C13.4,12.6 11.4,14.4 7.8,14.4S2,12.6 2,9.6C2,6.4 4.4,3.8 7.6,3.4Z", "#fff", "#523900", 1.1) + path("M12.6,8.4C13,12 11,13.8 7.8,13.8C5.6,13.8 4,13 3,11.6C7,12.6 11,11.8 12.6,8.4Z", "#f6eec5") + path("M5.4,7.4L8,7L7.6,9.8L6.4,11.2L5.6,9.6Z", "#ffa400") + path("M6.2,9L7.4,8.8L7.2,11.6H6.2Z", "#cd4a00")
                  + rect(4, 5, 1.8, 1.2, "#000", .3) + rect(8.4, 4.8, 1.8, 1.2, "#000", .3))
    d["c_pot"] = (inked("M3.4,1.4H12.6L11.4,4.4C13.6,5.6 14.6,7.6 14.4,9.6C14.2,12.8 11.8,14.4 8,14.4S1.8,12.8 1.6,9.6C1.4,7.6 2.4,5.6 4.6,4.4Z", "#cdbd83", "#000", 1.2) + path("M3.8,1.8H12.2L11.6,3.4H4.4Z", "#f6eec5") + path("M4.8,3.8H11.2L11.6,5H4.4Z", "#ee6200") + path("M2.2,7.4C5,8.6 11,8.6 13.8,7.4L14,9.4C11,10.6 5,10.6 2,9.4Z", "#318b00")
                  + "".join(path(f"M{x},{5.4}L{x + 1.4},{7}H{x - 1.4}Z", "#ee6200") for x in (4.8, 8, 11.2)) + path("M3,10.8C5.4,11.8 10.6,11.8 13,10.8C12.2,13 10.4,13.8 8,13.8S3.8,13 3,10.8Z", "#9c8b5a"))
    d["c_ore"] = (path("M.6,14.6C.4,11.8 1.8,10 4,9.6C5,6 6.6,2.6 9,2.6C11,2.8 11,5 12.4,6C14.8,8 15.6,11.6 15.4,14.6Z", "#000") + path("M4.8,9.4C5.8,6 7.2,3.6 8.8,3.6C10,4 9.8,6.4 9,8.6C7.6,9.8 6,10 4.8,9.4Z", "#009441") + path("M6.6,6.6L8.4,4.2L9,5.6L7.6,7.8Z", "#73ffa4") + path("M1.6,13.6C1.8,11.4 3,10.6 5,10.6L7.6,11.4L6.8,13.8Z", "#295a31") + path("M2.6,12L4.4,11.2L5,12.4L3.4,13Z", "#20bd6a")
                  + path("M10,7.4L12.4,7.4L14.4,11L14.2,13.8H10.4L11,10.4Z", "#6a4100") + path("M10.8,8L12,8.2L13,10.4L11.6,10.6Z", "#b45a00") + path("M7.8,10.4L10,9.4L10.2,12.6L8,13.6Z", "#525252"))
    # the maps
    for n, c in (("jar0", ("#8b41b4", "#e6a4f6")), ("jar1", ("#b44ad5", "#eab4f8")), ("jar2", ("#cd73e6", "#f4c8ff"))):
        jar = lambda y: (path(f"M4.4,{2.4 + y}H11.6L12.4,{4.6 + y}C14.6,{5.6 + y} 15.6,7.4 15.4,9.6C15.2,12.8 12.4,14.8 8,14.8S.8,12.8 .6,9.6C.4,7.4 1.4,{5.6 + y} 3.6,{4.6 + y}Z", c[0]) + path(f"M3.6,{6 + y}C6,{5 + y} 10,{5 + y} 12.4,{6 + y}C14,7.4 14.6,9 14.2,10.4C13.4,12.8 11,13.8 8,13.8S2.6,12.8 1.8,10.4C1.4,9 2,7.4 3.6,{6 + y}Z", c[1])
                         + path("M3,9.4C5,7.4 7.4,11 9.6,9S12.4,8.4 13.4,9.8C12.4,12.2 10,13 8,13S4,12.2 3,9.4Z", "#ffcdff") + ellipse(5, 7.4 + y * .5, 1.8, 1, "#fff", 'transform="rotate(-20 5 7)"') + line(f"M5.4,{3.4 + y}H10.6", "#b49cff", 1))
        d[n], d[n + "_up"] = jar(0), jar(-1.2)
    d["l_skull"] = dark_skull("#6a9c00", "#acf600", "up")
    d["l_gem"], d["l_box"] = rect(2, 2, 4, 4, "#8b7b20", .8) + rect(3, 3, 2, 2, "#f0c060", .5), rect(0, 0, 8, 8, "#734100", 1) + rect(1, 1, 6, 6, "#cd9441", .6) + rect(1, 1, 6, 1.2, "#e0ac5c", .5)
    d["l_door"] = rect(0, 0, 8, 8, "#625241", .8) + rect(1, 1, 6, 6, "#181820", .4) + rect(1, 1, 6, 2, "#8352ff", .4) + rect(1, 2.6, 6, 2, "#4818c8")
    d["l_cone"] = cone("#de8308")
    d["l_statue"] = (path("M.8,6.2H3V8.4H.8ZM13,6.2H15.2V8.4H13Z", "#ee6200") + path("M4.4,14.8C2.4,14.6 1.8,13.6 2.6,12.4C3.8,11 4,8 4,5.4C4,2.6 5.4,1.2 7.8,1.2S11.6,2.6 11.6,5.4C11.6,8 11.8,11 13,12.4C13.8,13.6 13.2,14.6 11.2,14.8Z", "#000", 'transform="translate(.4 .6)"')
                     + path("M4.4,14.2C2.6,14 2.2,13.2 2.8,12.2C4,11 4.2,8 4.2,5.4C4.2,2.8 5.6,1.4 7.8,1.4S11.4,2.8 11.4,5.4C11.4,8 11.6,11 12.8,12.2C13.4,13.2 13,14 11.2,14.2Z", "#ac2000") + path("M5.4,5.4C5.4,3.4 6.4,2.4 7.8,2.4L8.4,5.6L7.4,8.6L8,11.4L5.4,12.6C5.8,10.4 5.6,8 5.4,5.4Z", "#ee6200") + circle(6.6, 3.8, .8, "#ffbd00") + circle(9.4, 6.4, .7, "#ffbd00") + circle(6.4, 9.6, .7, "#ffbd00"))
    # where the train stops: a rose of five corners
    five = lambda x, y, r, a=0: "M" + "L".join(f"{x + r * math.sin(math.radians(a + 72 * i)):.2f},{y - r * math.cos(math.radians(a + 72 * i)):.2f}" for i in range(5)) + "Z"

    def rose(x, y, r, c, a):
        dark, line_, light = c
        w = r * .13
        coil = "M" + "L".join(f"{x + k * math.sin(t):.2f},{y - k * math.cos(t):.2f}" for i in range(9) for t, k in ((math.radians(a + 36 + 72 * i), r * (.1 + .062 * i)),))
        return (path(five(x, y, r - .5, a), dark, f'stroke="{dark}" stroke-width="{w * 1.5:.2f}" stroke-linejoin="round"') + path(five(x, y, r - w * 1.35, a), light, f'stroke="{line_}" stroke-width="{w:.2f}" stroke-linejoin="round"')
                + path(coil, "none", f'stroke="{line_}" stroke-width="{w:.2f}" stroke-linejoin="round" stroke-linecap="round"'))
    mint3, sun3 = ("#006a73", "#00c59c", "#30ecc4"), ("#ff8b00", "#ffc010", "#ffff73")
    for i, (x, y, r, a, c) in enumerate(((11, 12, 11.4, 8, mint3), (10.5, 10.5, 10.4, 20, mint3), (8, 8, 7.6, 8, mint3), (8, 8, 5.2, 8, mint3), (8, 8, 5, 0, mint3), (11, 12, 11.4, 8, sun3), (10.5, 10.5, 10.4, 20, sun3))):
        d[f"stop_{i}"] = rose(x, y, r, c, a)
    # the shop's board with the price
    tri = "".join(path(f"M{12 * i + 6 * (j % 2) - 2},{8 * j + (0 if up_ else 8)}h12l-6,{8 if up_ else -8}Z", c) for j, row in enumerate((("#311800", "#8b4100", "#522000"), ("#8b4100", "#311800", "#522000"), ("#522000", "#311800", "#8b4100"))) for i in range(-1, 6) for up_, c in ((1, row[i % 3]), (0, row[(i + 1) % 3])))
    d["shop_board"] = f'<clipPath id="sb"><path d="M0,0H55C60.6,2 64,6.6 64,12S60.6,22 55,24H0Z"/></clipPath><g clip-path="url(#sb)">{rect(0, 0, 64, 24, "#522000")}{tri}</g>' + group(d["gem"], 1, 3)
    return d | grounds()


def ground(x, y, c, wide=14):
    """A place's patch of ground: x, y its cell's corner; wide: half its width (8: the small one)."""
    return ellipse(x + 8, y + 8.5, 8, 5.5, c) if wide == 8 else ellipse(x + 16, y + 8, wide, 8, c)


def grounds():
    """The Rail Map's places: the ground they stand on, and four of the places."""
    out = {"ground_7": ground(0, 21, "#316220", 10.5), "ground_8": ground(0, 21, "#9cdef6", 12), "ground_10": ground(1, 10, "#d53910"), "ground_12": ground(0, 15, "#316220", 12), "ground_17": ground(0, 7, "#948339", 12),
           "ground_18": ground(0, 12, "#417352", 8), "ground_23": ground(0, 1, "#bda462", 8), "ground_25": ground(0, 2, "#738b00", 8), "ground_28": ground(0, 0, "#948339", 8), "ground_32": ground(0, 0, "#316220", 8),
           "p_arch.1": ground(0, 0, "#417352"), "p_tent.1": ground(0, 0, "#947331"), "p_cat.1": ground(0, 0, "#417352", 8), "p_cot.1": ground(0, 0, "#9cdef6", 8)}
    out["p_arch.0"] = ("".join(inked(p, "#8b6a4a", "#4a2900", 1) for p in ("M2.4,22L2.8,7.6H6.4L7.4,22Z", "M29.6,22L29.2,7.6H25.6L24.6,22Z")) + inked("M4.4,3.2L8.6,3.4L10.4,6L6.6,8.4L3.4,7ZM18.4,1.4H24.4L27.6,4.4L26.6,8.4L21.6,7.4Z", "#bd9c83", "#4a2900", 1) + inked("M8.6,16C9.6,10 12.4,8.4 16,8.4S22.6,10 23.6,16L22.4,20H9.6Z", "#bd9c83", "#4a2900", 1)
                     + ellipse(16, 11.4, 5.4, 2.8, "#e6decd") + ellipse(16, 11.6, 3.8, 1.8, "#8ca8f0") + path("M8.4,20.4C9.6,16.4 13,18 16,15.6C18.6,18 22.6,16.6 23.8,20.4Z", "#acc531") + line("M2.4,22.4C7,24.6 11,21.8 16,23.4S26,22.4 30,23", "#d8f8ff", 1.4))
    out["p_tent.0"] = (inked("M3.2,14.4C4.6,6.4 9.4,2.2 16,2.2S27.4,6.4 28.8,14.4C24,15.8 8,15.8 3.2,14.4Z", "#a4834a", BARK, 1.1) + path("M8.4,6.8C10.4,4.6 13,3.4 16,3.4S21.6,4.6 23.6,6.8C20,5.6 12,5.6 8.4,6.8Z", "#d5bd83") + line("M16,3.4L6.6,14.4M16,3.4L25.4,14.4", BARK, 2.4) + line("M16,3.4L6.6,14.4M16,3.4L25.4,14.4", "#debd39", 1.3)
                     + path("M14.8,9.4H17.2V15H14.8Z", BARK) + line("M13.6,8.6V15M18.4,8.6V15", "#debd39", 1.7) + circle(16, 3.2, 1.3, "#eedea4", f'stroke="{BARK}" stroke-width=".6"'))
    out["p_cat.0"] = (inked("M3.6,6.6L3.8,1.2L6.4,3H9.6L12.2,1.2L12.4,6.6L11.8,9H4.2Z", "#a46210", BARK, 1) + path("M4.4,2.6L6,4H7.2V8.4H4.8Z", "#cd8b00") + path("M6.8,4.6H9.2V8.8H6.8Z", BARK) + rect(4.6, 8.8, 2.4, 2.2, "#f4ecd8", .3) + rect(9, 8.8, 2.4, 2.2, "#f4ecd8", .3) + circle(5.6, 5.4, .6, "#eecd20") + circle(10.4, 5.4, .6, "#eecd20"))
    out["p_cot.0"] = (inked("M4.4,7.6H11.6V12.4H4.4Z", "#fff6bd", BARK, .9) + path("M7,9H9V12.6H7Z", BARK) + inked("M2.8,8.2L6.6,2.4H10L13.2,8.2Z", "#417352", BARK, 1) + path("M4.6,7.4L7.2,3.2H8.6L7.6,7.4Z", "#6aa47b") + inked("M10,1.4H11.8V4.4L10,3.2Z", "#836218", BARK, .6))
    return out
