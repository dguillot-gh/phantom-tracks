"""The train's lever, whistle and switch, the salvage arm, and the boards and numbers of the mini-games."""
from drawings import circle, digit, line, path, rect, text
from icons import BRASS, inked


def flip(s, w, h, how):
    """The drawing as the game keeps it, for a piece it shows mirrored (1: left-right, 2: upside down)."""
    return f'<g transform="translate({w if how & 1 else 0} {h if how & 2 else 0}) scale({-1 if how & 1 else 1} {-1 if how & 2 else 1})">{s}</g>'


def at(s, x, y):
    return f'<g transform="translate({-x} {-y})">{s}</g>'


def number(d, x0, x1, base, size, fill, outline, width=2.6):
    return text(str(d), x0, x1, base, size, fill, outline, width, bold=size * .085)


def high_score(x0, x1, brown):
    return rect(x0, -.2, x1 - x0, 7.2, "#fff", 1.2) + text("HIGH SCORE", x0 + 1.8, x1 - 1.8, 5.9, 6.6, brown, "#fff", .6)


def board(w, end, base, light, rows):
    s = rect(-3, 5, w + 6, 24, "#3c5c10") + rect(-3, 29, w + 6, 2, "#181c08") + rect(-3, 7, w + 6, 20, base) + "".join(rect(-3, y, w + 6, h, light) for y, h in rows)
    if not end:
        return s
    edge = "M40,5H4.4L3.2,6.4L3.8,9L3,11.6L4.8,13.8L4,15.4L5,16.6L3.2,19L4,21.4L3,23.2L4.8,24.6L3.6,26.6L4.4,29L5,31H40Z"
    return (f'<clipPath id="bd"><path d="{edge}"/></clipPath><g clip-path="url(#bd)">' + s + path("M2,4H8L7,8L8.2,11L6.8,14L8,17L6.8,20L8,23L7,26L8,29H2Z", "#3c5c10") + line("M7.4,8L8.4,11L7.2,14L8.4,17L7.2,20L8.4,23L7.4,26.4", "#4c6c28", 1.4) + rect(4.6, 29, 40, 3, "#181c08") + "</g>")


BR = ("#f4ecac",) + BRASS


def shell_joint(x, y0, y1):
    return rect(x, y0, 5, y1 - y0, "#000", 1.6) + rect(x + .9, y0 + .9, 3.2, y1 - y0 - 1.8, BR[2], 1) + rect(x + .9, y0 + .9, 3.2, (y1 - y0) * .4, BR[1], 1) + line(f"M{x + 1.6},{y0 + 1.7}H{x + 2.8}", BR[0], .9)


def ph():
    d = {}
    d["sv_arrow"] = path("M.6,8L7.6,4.2V11.8Z", "#fcfc04", 'stroke="#282004" stroke-width="1.6" stroke-linejoin="round" paint-order="stroke"')
    d["sv_frame"] = line("M20,2.4H3.6V30.4H20", "#000", 3.2, 'style="stroke-linejoin:miter;stroke-linecap:butt"') + line("M20,2.4H3.6V30.4H20", "#fcfc04", 1.2, 'style="stroke-linejoin:miter;stroke-linecap:butt"') + rect(0, 12, .9, 9, "#000")
    d["sv_knob"] = (circle(8, 7.5, 7.1, "#000") + circle(8, 7.5, 6.2, "#a82010") + circle(8, 7.1, 5.8, "#fc4828") + rect(3.8, 6, 8.4, 3, "#ffa8a0", .8) + path("M8,2L11,5.4H5ZM8,13L5,9.6H11Z", "#000", 'stroke="#000" stroke-width=".7" stroke-linejoin="round"'))
    d["sv_drum"] = (rect(2, 11, 28, 11, "#000", 1.4) + rect(3, 12, 26, 9, BR[2], .8) + rect(3, 12, 26, 4, BR[0], .8) + rect(4, 3, 24, 27, "#000", 1.6) + rect(5, 4, 22, 25, BR[1], .9) + rect(5, 4, 22, 6.5, BR[0], .9) + rect(5, 15, 22, 13, BR[2])
                    + rect(5, 17, 22, 1.4, BR[3]) + rect(5, 21, 22, 4.4, BR[3]) + line("M5.7,5V28", BR[0], 1.3) + rect(25.6, 4.4, 1.4, 24, BR[3]) + line("M15.5,6.4V26.4", "#000", 2.8, 'style="stroke-linecap:butt"') + line("M12.6,6.5H18.6M12.6,26.3H18.6M12.6,16.4H18.6", "#000", 1.3, 'style="stroke-linecap:butt"'))
    d["sv_shell"] = (inked("M16,5C18.4,4.4 21,4 23.6,4.6L26,5V13.4C23,13.4 20,13.8 17,13L14,13.4V6Z", BR[1], "#000", 1.8) + path("M18,5.6L20.8,12.6H18.6L16.4,8ZM22.4,5.2L24.6,12.8H22.6L20.6,5.4Z", BR[2])
                     + circle(10.8, 9, 6.3, "#000") + circle(10.8, 9, 5.4, BR[1]) + line("M10.8,9.2C11.6,8.4 12.6,9.6 11.4,10.6C9.6,11.8 7.6,9.6 9,7.6C10.8,5.4 14.6,7 14,10.4C13.4,13 10,13.8 7.8,12.2", BR[3], 1.1) + line("M6.6,7.2C7.6,5.4 9.4,4.4 11.2,4.6", BR[0], 1)
                     + shell_joint(25.8, 1, 13.6) + rect(30.4, 4.6, 4, 6, BR[2]))
    claw = "M8,13C11,12 14,12.6 16,15L18.6,12.4L18.8,4.4C19,3.6 20.6,3.6 21,4.4L21.4,11.8C24.4,13.6 26,17.6 25.4,21.4L31,25.6L28.4,27.4L24.2,26.4L24.6,29.4L22.4,28L20.6,31L19.4,28L16.6,28.6L16.6,25.4C13,23.6 11.6,20.4 8,20Z"
    d["sv_claw"] = (rect(-3, 13.6, 6, 6.4, BR[2]) + inked(claw, BR[2], "#000", 1.8) + path("M8.6,13.4C11,12.8 13.4,13.4 15.4,16L18,18.6L16.6,23.4C13.6,21 11.6,18.4 8.6,17.4Z", BR[1]) + path("M8.6,17.4C11.6,18.4 13.6,21 16.6,23.4L17,25C13.4,23.2 11.8,20.2 8.6,19.6Z", BR[3])
                     + circle(21, 17.6, 4.6, BR[1]) + line("M21.2,17.6C22.4,17 22.8,19 21,19.6C18.6,20 17.8,17 19.6,15.4C22,13.6 25,16.4 23.8,19.6", BR[3], .9) + line("M19.7,5V12", BR[0], .8) + path("M18,24.4C20,25.6 23,25.4 25,22.4L29.6,26L24,25.2L20.4,29.4L18.6,26.8Z", BR[1]) + shell_joint(2.2, 9.8, 22.6))
    d["sv_rope"] = rect(-3, .8, 38, 6.2, "#000") + rect(-3, 1.6, 38, 4.4, BR[2]) + "".join(path(f"M{x},1.4H{x + 2.4}L{x + 1.4},5.9H{x - 1}Z", BR[1]) + line(f"M{x + .4},2.1H{x + 1.8}", BR[0], .8) + line(f"M{x + 2.7},1.2L{x + 1.6},6.4", BR[3], .7) for x in range(-3, 36, 3))
    d["slash"] = line("M-1,-1L9,9", "#fff", 5.4, 'style="stroke-linecap:butt"') + line("M-1,-1L9,9", "#f80404", 3.2, 'style="stroke-linecap:butt"')
    d["high"] = high_score(0, 42, "#744004")
    rows = [(y, 1) for y in range(9, 27, 2)]
    d["board_end"], d["board_mid"] = board(32, True, "#6c9830", "#88b44c", rows), board(32, False, "#6c9830", "#88b44c", rows)
    for i in range(10):
        d[f"sc{i}"] = number(i, 1.1, 10.1, 12.4, 13.4, "#203018", "#fff")
        if i:
            d[f"sp{i}"] = digit(i, "#fff", "#402810", 11.7, 10.4)
    return d


# the lever: knob, its band, collar, frame, frame's light, inside, line round it
LEVER = ("#781c04", "#98480c", "#e49c2c", "#ace000", "#74c800", "#a4580c", "#ffc404", "#fff014", "#580404", "#400000")
LEVER_HELD = ("#c42c0c", "#cc5814", "#ecc030", "#ffec88", "#ffe060", "#d46414", "#ffcc04", "#fff014", "#b81400", "#780000")


def lever(turn, x, y, c):
    """Drawn level (turn 0, the hole's middle at 36.5,17) and turned to its place."""
    knob, wood, shine, band, low, collar, frame, light, inside, ink = c
    s = path("M24,5H60V30H24ZM29,10V24H43.4V10Z", ink, f'fill-rule="evenodd" stroke="{ink}" stroke-width="1.8" stroke-linejoin="round"')
    s += path("M24.4,5H60V30H24.4ZM29,10V24H43.4V10Z", frame, 'fill-rule="evenodd"') + line("M25.4,29V6H60", light, 1.3, 'style="stroke-linecap:butt;stroke-linejoin:miter"')
    s += path("M28.4,9.4H44V24.6H28.4ZM30.8,11.8V22.2H41.8V11.8Z", inside, 'fill-rule="evenodd"')
    s += inked("M7,3.6C10,3 14.6,4 17.4,6.4V26.8C14.4,29.6 9,30.4 5,29.4C1.6,28 .8,23 1,17S2.4,5 7,3.6Z", knob, ink, 1.6)
    s += path("M6,5C9.4,4.4 12,5.6 12.4,8V21C10.4,21.4 8,20.4 6,18.4C3.6,16 2.4,12.6 3,9.4C3.4,7 4.4,5.6 6,5Z", wood) + line("M3.4,18.4C5.4,21.4 8.4,23.4 12,23.4M4.8,14.6C6.4,17 9,18.6 12,18.6", knob, 1.3)
    s += path("M4.6,6.2C7,4.8 9.6,5.4 10.2,7C10,8.8 8,9.2 6.6,10.6C5.4,11.8 3.8,11.4 3.6,9.8C3.4,8.2 3.8,7 4.6,6.2Z", shine)
    s += path("M12.4,4.8H15.6L17,6.4V27L15.2,28.6H12.4Z", band) + path("M12.4,21.6H17V27L15.2,28.6H12.4Z", low)
    s += rect(18.4, 2.6, 5.6, 28, knob, 1.6, f'stroke="{ink}" stroke-width="1.6" paint-order="stroke"') + rect(19.4, 9, 3.6, 15.6, collar, .8)
    return f'<g transform="translate({x} {y}) rotate({turn}) translate(-36.5 -17)">{s}</g>'


WOOD = ("#e08404", "#984c00", "#ac5c00", "#743c0c", "#501800", "#340008")


def tile(x, y, w, h, turn, sign, lit):
    """One gear's tile: a raised one, or a sunk one with its sign lit."""
    s = rect(0, 0, w, h, WOOD[5], 1.2, f'stroke="{WOOD[4]}" stroke-width="1.6"')
    if lit:
        s += rect(1, 1, w - 2, h - 2, WOOD[3], 1.4)
    else:
        s += rect(.4, .4, w - .8, h - .8, "#c86c00", .9) + rect(1.2, .8, w - 2.6, h - 2.6, WOOD[2], .7) + rect(2.4, 2, w - 4.8, h - 4.8, WOOD[1], .6)
    return f'<g transform="translate({x} {y}) rotate({turn})">{s}{sign}</g>'


def panel(lit=None):
    """The board behind the lever, its upper part (32x64) from its top; the signs: fast, slow, stopped."""
    s = path("M8,12L2.4,66H40V12Z", WOOD[5]) + line("M8.4,13L3,66", "#1c0004", 1.4) + line("M9.6,13L4.6,66", WOOD[1], 1.4) + line("M12,14L7.6,66", WOOD[2], 1.4) + line("M10.9,14L6.2,66", WOOD[5], .9) + path("M13.4,15L9,66H25L27,17Z", WOOD[4])
    col = lambda k, on: on if lit == k else "#044404"
    ink = lambda k: f'stroke="{WOOD[3] if lit == k else WOOD[5]}" stroke-width=".8" stroke-linejoin="round" paint-order="stroke"'
    s += tile(13.4, 19.4, 12.2, 12.4, 7, path("M6.4,1.2L10.4,6.2H8.4L10.4,10.4L6.8,9.4L2.6,10.4L4.6,6.2H2.4Z", col(0, "#28f490"), ink(0)), lit == 0)
    s += tile(12.2, 34, 12, 12.2, 4, path("M6.2,2.8L10,9H2.4Z", col(1, "#c8f420"), ink(1)), lit == 1)
    s += tile(10, 50, 12, 12.2, 1, rect(2, 3, 8, 2.8, col(2, "#fcd404"), .3, ink(2)) + rect(2, 7, 8, 2.8, col(2, "#fcd404"), .3, ink(2)), lit == 2)
    top = "M10.4,2.4L13.6,2.6L40,14.8V21L7,13.2L6.8,10.4Z"
    return s + inked(top, WOOD[1], "#300008", 1.6) + path("M10.6,3L13.4,3L40,15.4V18.6L9,8.4Z", WOOD[2]) + line("M7.6,10L10.8,3.2L13.4,3.4L40,15.6", WOOD[0], .9)


def panel_low(lit=False):
    s = path("M2.4,-4L4.4,22H40V-4Z", WOOD[5]) + line("M3.2,-4L4.4,18", "#1c0004", 1.2) + line("M4.4,-4L5.4,18", WOOD[1], 1.3) + line("M7.6,-4L8.6,18", WOOD[2], 1.3) + path("M9.6,-4L10.6,18L26,16L25,-4Z", WOOD[4])
    s += tile(12.2, .8, 11.6, 11.6, -4, path("M2.4,3.6C3.8,5 7.8,5 9.2,3.6L8.8,7.2L5.8,9.2L3,7.2Z", "#fc9404" if lit else "#044404", f'stroke="{WOOD[3] if lit else WOOD[5]}" stroke-width=".8" stroke-linejoin="round" paint-order="stroke"'), lit)
    return s + inked("M3.2,20.4L40,11.4V16L8,30L5.2,29.6Z", WOOD[1], "#300008", 1.6) + path("M4.4,21L40,12.4V13.8L6,25.4Z", WOOD[2]) + line("M7,29L4,20.8L40,12", WOOD[0], .9)


# the whistle's cord: rope, its shade, its light, bead, its shade, its light, collar, its shade, its light, line
CORD = ("#cc7c3c", "#a05028", "#e4a440", "#941c04", "#64140c", "#dc5450", "#94806c", "#6c443c", "#dcc0b0", "#2c1414")
CORD_HELD = ("#e48c40", "#b45818", "#f4bc40", "#cc4c04", "#b04c0c", "#f48050", "#cc9c68", "#b86c38", "#f0d0b0", "#a05418")


def rope(c):
    return (path("M4,20V6.4L6.4,3.6L9.6,3L11,1.6H13L13.4,5V20Z", c[9], f'stroke="{c[9]}" stroke-width=".8" stroke-linejoin="round"') + path("M4.4,20V6.6L6.8,4.2L10,3.6L11.2,2.2H12.6L12.8,5V20Z", c[0])
            + line("M12.4,5V20", c[1], 1) + "".join(line(f"M5.6,{y}C7,{y - 1} 9,{y - 2.6} 11,{y - 4}", c[2], 2.3) for y in (8.6, 15.4)) + "".join(line(f"M4.6,{y}C7.4,{y - .8} 10.4,{y - 3} 12.8,{y - 5}", c[1], .7) for y in (11.6, 18.4)))


def cord_body(c, lean):
    def collar(y):
        return rect(2.4, y, 11.2, 5.6, c[9], 1.4) + rect(3.1, y + .8, 9.8, 4, c[6], .9) + rect(3.1, y + .8, 3.2, 4, c[8], .9) + rect(11, y + .8, 1.9, 4, c[7], .8)
    s = rect(3.6, 7, 9, 26, c[9]) + rect(4.4, 7, 7.4, 26, c[4])
    s += inked("M4.6,8.4H11.4C13.6,10.4 14.4,13 14.4,16S13.4,22 11.4,24.4H4.6C2.6,22 1.6,19 1.6,16S2.4,10.4 4.6,8.4Z", c[3], c[9], 1.4) + path("M9,8.6H11.4C13.4,10.6 14.2,13 14.2,16S13.2,22 11.4,24.2H8C7.6,18 8,14 9.4,12.4Z", c[4])
    s += f'<ellipse cx="5.8" cy="12.6" rx="1.4" ry="2.9" fill="{c[5]}"/>' + collar(2.8) + collar(24.8)
    return f'<g transform="translate({-lean * 16:.2f} 0) skewX({lean * 57.3:.2f})">{s}</g>'


def cord_knot(c):
    return inked("M4.4,1.2H13C14.6,2.6 14.6,5 13,6.8L11.6,7.8H5.6L4,6.6C2.8,4.8 3,2.6 4.4,1.2Z", c[0], c[9], 1.2) + path("M5,1.8H11.6C11.4,4 9.6,5.8 6,6.4L4.6,5.8C3.8,4.4 4,2.8 5,1.8Z", c[2]) + line("M7,6.6C9.8,6 11.8,4.2 12.2,2", c[1], .7)


def cord_tail(c, swung):
    s = rect(4.6, -2, 8, 6.4, c[9], .8) + rect(5.4, -2, 6.4, 6, c[3], .6) + rect(8.8, -2, 3, 6, c[4])
    s += inked("M4.4,3.6H12.4L13.8,5.4L13.4,7.6L11.6,9.4L9.6,8.2L8,7.4L7.4,9.6L4.8,9.8L3.4,8.6L1.4,7.6L2.6,5.6Z", c[0], c[9], 1.3) + path("M4.8,4.2H8L6.4,8.6L4.8,9L3.6,7L2.6,6.6ZM9.4,4.6L12,4.2L12.6,6.4L11.4,8L9.8,6.8Z", c[2])
    return f'<g transform="translate(.4 .6) rotate(-16 8 3) translate(.6 0)">{s}</g>' if swung else s


def switch_lever():
    s = inked("M14.4,1.4C19,.6 23.4,3 23.6,8L24.4,22L26,24.4V27.6L8,29.4L7.6,26.6L8.8,24.6L4.6,18C1.6,14 1,9 4,6C6.6,3.4 10.4,2 14.4,1.4Z", "#a85c10", "#000", 1.8)
    s += path("M14,3.4C18,3 20,6 20,10V18.4L10,19.6C7.4,16.6 6.8,13 7,9.4C8.4,5.8 11,3.8 14,3.4Z", "#c07818") + path("M13.4,4.6C17.4,4.4 18.8,8 18.6,12.4L16,11.4C15.6,9 14,8 11.6,9.4L9,8.6C10,6 11.6,4.8 13.4,4.6ZM9,13L12.4,12.4L14,17.6L10.6,18.6Z", "#d0a044", 'opacity=".85"')
    s += path("M4.8,18.6L22.8,16.4L23.2,23L8.6,25Z", "#046458") + path("M9,18.4L19,17.2L18.8,22.6L10,24Z", "#0ca890") + path("M8.6,25L22.8,23.4L24.6,25.6L24.4,27L8.8,28.8Z", "#10806c") + path("M10,25.8L20.8,24.6V26.8L10.2,28.2Z", "#c8c8bc")
    s += path("M3.4,33.4L6,31.6L29,28.8C30.4,28.8 31.2,29.4 31.2,30.8V60H9L4,38Z", "#743404", 'stroke="#000" stroke-width="1.8" stroke-linejoin="round" paint-order="stroke"') + line("M5,33.6L29.6,30.4", "#a85c10", 1.4)
    s += path("M8,36L26.8,32.8L27.4,49.8L12.2,52.4Z", "#f0c404", 'stroke="#a07008" stroke-width=".8" stroke-linejoin="round"') + path("M9.8,37.4L25.6,34.6L26,48.6L13.4,50.6Z", "#000") + path("M11.4,38.2L25.6,35.6L26,48.6L14.4,50.4Z", "#046458")
    return s + inked("M12.6,43.6L18,37.6V40.4L24,39.6V44.6L18.8,45.2V48.4Z", "#ff7c04", "#743404", 1.3)


def switch_base():
    teal, light, dark, ink = "#044c5c", "#046c8c", "#04343c", "#001014"
    s = "".join(line(p, "#04302c", 2.6) for p in ("M5,14L17,25M17,11L5,25M1.4,23.4H10", "M91,14L79,25M79,11L91,25M94.6,23.4H86"))
    s += path("M16.6,26L13,8.6L14.6,5.4C25,2 36,.6 48,.6S71,2 81.4,5.4L83,8.6L79.4,26Z", teal, f'stroke="{ink}" stroke-width="1.6" stroke-linejoin="round" paint-order="stroke"')
    s += line("M14.6,6.4C25,3 36,1.6 48,1.6S71,3 81.4,6.4", light, 1.2) + line("M15.4,8L18.6,24", light, 1.6) + line("M80.6,8L77.4,24", light, 1.6)
    s += "".join(line(f"M38,{y}C42,{y - 1} 46,{y + .6} 50,{y}S56,{y - .6} 58,{y}", light, .9, 'opacity=".6"') for y in (7, 11, 15, 19, 23))
    half = path("M20.2,7.4L36,5V20L22,22Z", "#08a888", f'stroke="{dark}" stroke-width="1.4" stroke-linejoin="round" paint-order="stroke"') + inked("M21,14L27,7V10.4L34.4,9V16.2L28.4,16.6V20Z", "#04586c", ink, 1)
    return s + half + f'<g transform="translate(96 0) scale(-1 1)">{half}</g>'


def cloth():
    """The timer's cloth in the animal scenes: a pattern of triangles, 24 wide."""
    s = '<clipPath id="cl"><path d="M-3,5H28.4L30.2,8L31,14V21L29,30L28,32H-3Z"/></clipPath><g clip-path="url(#cl)">' + rect(-3, 5, 40, 30, "#501800")
    for x in range(-24, 49, 24):
        s += path(f"M{x},4.6L{x + 5.6},15H{x - 5.6}Z", "#743c0c") + path(f"M{x + 12},4.6L{x + 18},15H{x + 6}Z", "#340008") + path(f"M{x - 5},16H{x + 5}L{x},25.6Z", "#340008")
        s += "".join(path(f"M{x + k},16L{x + k + 5.4},26H{x + k - 5.4}Z", "#743c0c") for k in (6, 18)) + path(f"M{x},25L{x + 2.4},30H{x - 2.4}ZM{x + 1.6},26H{x + 10.4}L{x + 9},27.4H{x + 3}Z", "#743c0c")
    return s + rect(-3, 15, 40, 1, "#340008") + rect(-3, 30, 40, 3, "#340008") + "</g>"


def st():
    d = {}
    d["lv_panel"], d["lv_low"], d["lv_low_on"] = panel(), panel_low(), at(panel_low(True), 9, 0)
    for k, (n, x, y) in enumerate((("fast", 11, 18), ("slow", 9, 31), ("stop", 8, 48))):
        d["lv_on_" + n] = at(panel(k), x, y)
    for h, c in (("", LEVER), ("_h", LEVER_HELD)):
        d["lv_slow" + h], d["lv_fast" + h], d["lv_stop" + h], back = lever(5, 36, 18, c), lever(13, 37, 20.2, c), lever(0, 36.5, 17, c), lever(-5, 37, 14.5, c)
        d["lv_back" + h], d["lv_back_f" + h] = back, flip(at(back, 17, 0), 32, 32, 2)
    for h, c in (("", CORD), ("_h", CORD_HELD)):
        d["co_rope" + h], d["co_knot" + h], d["co_tail" + h], d["co_tail_s" + h] = rope(c), cord_knot(c), cord_tail(c, False), cord_tail(c, True)
        for n, lean in (("0", 0), ("r1", .085), ("r2", .13), ("l1", -.085), ("l2", -.13)):
            d[f"co_body_{n}{h}"] = cord_body(c, lean)
    d["sw_lever"], d["sw_base"], d["cloth"] = switch_lever(), switch_base(), cloth()
    ring = lambda ink, white: (rect(5, .2, 6, 4, white, 1) + circle(8, 9, 7.2, white) + rect(6.2, 1.2, 3.6, 3.4, ink, .6) + circle(8, 9, 5.3, white, f'stroke="{ink}" stroke-width="1.8"') + line("M7.6,6.4V9.4H9.6", ink, 1.2))
    d["clock"], d["high"] = ring("#643404", "#fff"), high_score(4, 45, "#643404")
    rows = [(10, 2), (15, 2), (20, 2), (25, 2)]
    d["board_end"], d["board_mid"], d["board_8"] = board(32, True, "#6c9830", "#7ca040", rows), board(32, False, "#6c9830", "#7ca040", rows), board(8, False, "#6c9830", "#7ca040", rows)
    mark = lambda xs, c: "".join(line(f"M{x},3.2L{x - .6},5.4", "#fff", 3.6) for x in xs) + "".join(line(f"M{x},3.2L{x - .6},5.4", c, 1.5) for x in xs)
    d["min"], d["sec"], d["min_r"], d["sec_r"] = mark((3.4,), "#203018"), mark((2.6, 5.6), "#203018"), mark((3,), "#cc0404"), mark((2.2, 5.4), "#cc0404")
    d["up"] = path("M2.6,2.1H5.4L8,7.6H0Z", "#b4083c") + path("M2.6,2.1H5.4L7.3,5.9H.7Z", "#ff3464")  # (two of them, two pixels apart)
    for i in range(10):
        d[f"sc{i}"] = number(i, 3.4, 13, 13.4, 14, "#203018", "#fff")
        d[f"sk{i}"] = number(i, 3.4, 13, 13.4, 14, "#000", "#000")
        d[f"re{i}"] = digit(i, "#cc0404", "#fff", 11.2, 10.4)
        if 0 < i < 10 and i != 6:   # (the 6 is the 9 turned round)
            d[f"big{i}"] = number(i, 2, 14.2, 20.2, 21, "#000", "#fff", 2.6)
    o = number(0, 2, 14.2, 20.2, 21, "#000", "#fff", 2.6)   # (the 0's lower end is its upper one upside down)
    half = '<clipPath id="top"><rect x="-3" y="-3" width="22" height="15.02"/></clipPath>' + f'<g clip-path="url(#top)">{o}</g>'
    d["big0"] = half + f'<g transform="translate(0 24) scale(1 -1)">{half.replace("top", "low")}</g>'
    return d
