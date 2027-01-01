"""The item icons and the ship's and train's controls, drawn like the rest (drawings.py)."""
from drawings import GREEN, ORANGE, circle, digit, heart, line, path, rect, text  # noqa: F401

DARK = "#100808"


def inked(d, fill, ink=DARK, width=1.2):
    return path(d, fill, f'stroke="{ink}" stroke-width="{width}" stroke-linejoin="round" paint-order="stroke"')


def diamond(c):
    s = path("M7.5,1.4L13.3,8.2L7.5,14.6L1.7,8.2Z", "#04045c", 'stroke="#04045c" stroke-width="1" stroke-linejoin="round" transform="translate(.4 .5)"')
    s += path("M7.5,1.4L13.2,7.8L7.5,14L1.8,7.8Z", "#fff", 'stroke="#fff" stroke-width="1.2" stroke-linejoin="round"')
    if c is None:
        return s + path("M7.5,4L10.8,7.8L7.5,12L4.2,7.8Z", "#c4c4c4")
    top, low = c
    return (s + path("M7.5,3L11.8,7.7L7.5,12.6L3.2,7.7Z", "#7c4c04", 'stroke="#7c4c04" stroke-width=".6" stroke-linejoin="round"') + path("M7.5,3.6L11,7.6H4Z", top)
            + path("M4,7.6H11L7.5,11.8Z", low) + path("M8.6,5.4L10.4,7.4L9.4,7.9L8,6.4Z", "#fff"))


def ship_heart(x, y, w, h, back, c):
    s = heart(2, 4, 11, 10.3, "#040468") + (heart(2, 3, 11, 10.1, "#fff") if back else "")
    return s + heart(x, y, w, h, c[0]) + heart(x + w * .1, y + h * .1, w * .76, h * .74, c[1]) + heart(x + w * .18, y + h * .15, w * .58, h * .55, c[2]) + circle(x + w * .75, y + h * .27, .65, "#fff")


def potion(dark, light, shine):
    glass = "M5.4,1.4H10.8V3.2L11.2,4.4C15.4,4.6 16,8 13.8,9.4C15.2,12.4 13.4,15 8.1,15S1,12.4 2.4,9.4C.2,8 .8,4.6 5,4.4L5.4,3.2Z"
    return (path(glass, DARK, f'stroke="{DARK}" stroke-width="1.3" stroke-linejoin="round"') + path(glass, "#fff")
            + path("M4.7,5.6C3,5.4 2.4,7 3.4,8.2C4.2,7.6 4.7,6.6 4.7,5.6ZM11.5,5.6C13.2,5.4 13.8,7 12.8,8.2C12,7.6 11.5,6.6 11.5,5.6Z", DARK)
            + path("M6.4,5.2H9.8C9.8,7.4 13,9.4 13,11.8C13,13.4 11,14 8.1,14S3.2,13.4 3.2,11.8C3.2,9.4 6.4,7.4 6.4,5.2Z", dark)
            + path("M6.8,5.4H8.8C8.8,8 10.6,9 10,11C9,12 5,12 3.9,11.6C4,9.6 6.8,8 6.8,5.4Z", light)
            + f'<ellipse cx="5.7" cy="9.4" rx=".8" ry="1.1" fill="{shine}" transform="rotate(30 5.7 9.4)"/>' + line("M5.9,2.9H10.3", "#b8b8b8", .8))


def hourglass(on):
    rim, shade, sand, glass = ("#e4d430", "#c89c10", "#e0b010", "#58a880") if on else ("#a8a48c", "#7c7868", "#a8a08c", "#848480")
    cap, ink = ("#a8c4c8", "#1c3830") if on else ("#c8c8c8", "#303430")
    s = f'<ellipse cx="16" cy="17.4" rx="13" ry="13.4" fill="{"#143028" if on else "#1c2424"}"/>' + circle(16, 15.4, 13.4, "#000") + circle(16, 15.4, 12.7, shade) + circle(15.6, 14.8, 12, rim)
    s += circle(16, 15.4, 9.3, "#fff")
    s += inked("M11.2,9.6H20.8C20.8,13 17.4,13.8 17.4,16S20.8,19 20.8,22.4H11.2C11.2,19 14.6,18.2 14.6,16S11.2,13 11.2,9.6Z", glass, ink, 1)
    s += path("M12.6,12C14,13.6 15.2,14.6 15.4,16V19.4C14,20 12.6,20.6 12.2,21.8H19.8C19.4,20.6 18,20 16.6,19.4V16C16.8,14.6 18,13.6 19.4,12Z", sand) + line("M12.8,10.6C13,12 13.6,12.8 14.4,13.6", "#fff", .7, 'opacity=".8"')
    for y in (5, 22):
        s += rect(10.6, y, 10.8, 2, cap, .9, f'stroke="{ink}" stroke-width=".8"') + rect(9.2, y + (2.2 if y < 9 else -2), 13.6, 1.9, cap, .9, f'stroke="{ink}" stroke-width=".8"') + line(f"M12,{y + .8}H16", "#fff", .5)
    return s


def button(label, x0, x1, c, base=13.6, size=10.4):
    body, rim, band, ink, letters = c
    return (rect(.2, .8, 31.6, 19.6, "#000", 2.6) + rect(1, 1.6, 30, 18, rim, 2) + rect(1.9, 2.5, 28.2, 16.2, body, 1.4) + rect(1.9, 6, 28.2, 4, band)
            + text(label, x0, x1, base, size, letters, ink, 2.4))


BRASS = ("#d4c85c", "#9c8038", "#6c4818")


def planks(w, h, top=0):
    return rect(-3, top, w + 6, h + 3, "#a85800") + "".join(rect(-3, y, w + 6, .9, "#8c4800") for y in range(1, h + 3, 2) if y >= top)


def deck(h, corner):
    rail = rect(-3, -3, 4, h + 6, "#000") + rect(1, -3, 1, h + 6, "#d87c3c") + rect(2, -3, 1, h + 6, "#442804") + rect(3, -3, 1, h + 6, "#d87c3c")
    if not corner:
        return planks(32, h) + rail
    return (path("M40,0H4C1.6,0 0,2.2 0,4V24H40Z", "#000") + '<clipPath id="dk"><path d="M40,1H4.2C2.2,1 1,2.6 1,4.2V24H40Z"/></clipPath><g clip-path="url(#dk)">' + planks(32, h, 3) + rect(1, 0, 1, 30, "#d87c3c")
            + rect(2, 4, 1, 30, "#442804") + rect(3, 3, 1, 30, "#d87c3c") + path("M40,1H4.2C2.4,1 1,2.6 1,4.2V6H3L4,3.4H40Z", "#dca080") + "</g>")


def tube(d, extra=""):
    return line(d, "#000", 5, extra) + line(d, BRASS[1], 3.2, extra) + line(d, BRASS[0], 1.5, 'transform="translate(-.5 -.5)"')


def ph():
    d = {}
    d["it_chu"] = (inked("M2,3.4L3.2,.9L5,2.6C8,1.6 12,2 14,4.4C15.6,7 15,10.6 12.6,12.4C9,14 4.6,13.8 2.4,11.8C.6,9.6 .6,6 2,3.4Z", "#0844b0", "#041c50", 1.2)
                   + path("M2.4,3.8L3.4,1.8L4.6,3.2C3.4,5.4 3.2,8.4 4.2,11.4C1.6,9.6 1.2,6.4 2.4,3.8Z", "#1068f8") + line("M5.4,2.8C6.4,2.4 7.2,2.4 8,2.6", "#f8dc08", 1.1)
                   + path("M.7,9.4C2.2,9.8 3,10.8 3,12.6C1.4,12.4 .6,11 .7,9.4ZM14.9,7C15.6,9.6 14.4,12 11.6,13.2C11.2,11.6 12.8,8.4 14.9,7Z", "#b8a42c", 'stroke="#282008" stroke-width=".6"')
                   + '<ellipse cx="6" cy="8.8" rx="1.8" ry="1.5" fill="#f8dc08"/><ellipse cx="6.6" cy="8.5" rx=".8" ry=".9" fill="#103060"/>' + line("M9,4.4C11,4.4 12.6,5.4 13,7", "#2c78f0", .8))
    limb = lambda t: (f'<g transform="{t}">' + rect(-5.4, -2.2, 10.8, 4.4, DARK, 1) + rect(-4.6, -1.4, 9.2, 2.8, "#b88c00", .5) + rect(-2.4, -1, 4.8, 1.6, "#f8f400", .5)
                      + rect(-5, -1.7, 2.2, 3.4, "#94a0a0", .6) + rect(2.8, -1.7, 2.2, 3.4, "#94a0a0", .6) + "</g>")
    d["it_bow"] = (line("M12.6,4.6L4.4,12.8", DARK, 1.6) + line("M12.6,4.6L4.4,12.8", "#a8b0b0", .8) + limb("translate(10 2.3)") + limb("translate(2.4 10.4) rotate(90)")
                   + line("M2.6,2.4L11,11", DARK, 2.4) + line("M2.6,2.4L11,11", "#c08c10", 1.3) + inked("M9.2,10L10.2,9L13.4,10.4L12,14L9.4,12.6Z", "#e82c2c", DARK, .7) + path("M10.4,9.2L13.2,10.5L12.8,11.6Z", "#841010")
                   + inked("M.4,.4L4,.9L3.4,2.6L1.4,3.8Z", "#c0c4c4", DARK, .7))
    d["it_shovel"] = (line("M9,7L12.4,3", DARK, 3.2) + line("M9,7L12.4,3", "#a05014", 1.9) + line("M9.2,6.2L12,2.9", "#c89010", .7) + line("M10.8,1.2L14,4.2", DARK, 3) + line("M10.8,1.2L14,4.2", "#c08c10", 1.7)
                      + inked("M3.4,5C1,6.4 .4,10.4 1.4,13.6C2.6,15.2 7,15.2 8.6,13.8C10.6,12.4 11.4,10.6 10.6,9.2C9,9.8 7.6,9 6.6,7.6C5.8,6.4 5.6,5 5.6,4.4C4.8,4.4 4,4.6 3.4,5Z", "#8c9898", DARK, .9)
                      + path("M4,14.2C3.2,11.4 4.4,9.4 7,9C8.2,10 9.4,10.2 10.4,10C10.2,12.8 7.6,14.4 4,14.2Z", "#d4d4d4") + line("M2.6,7.2C1.8,9 1.8,11.4 2.4,13", "#c0cccc", .7) + circle(6.9, 7.9, 1.7, "#0848b0", 'stroke="#101828" stroke-width=".6"') + circle(6.5, 7.5, .65, "#78b4ff"))
    d["it_potion_p"] = potion("#440088", "#9050d0", "#fff")
    d["it_potion_r"] = potion("#880404", "#d05050", "#fff")
    d["it_hammer"] = (line("M9.6,9.4L14.4,14.4", DARK, 3.4) + line("M11,10.8L14.2,14.2", "#1468f8", 2) + line("M9.6,9.4L11,10.8", "#a8b0b0", 2)
                      + inked("M1.4,7.6L7.4,1L12.4,6.4L5.6,13Z", "#94440c", DARK, 1.2) + path("M4,10.6L10,4L12.2,6.4L5.6,12.8Z", "#801010") + line("M1.6,7.7L5.5,12.6M7.5,1.3L12.1,6.3", "#c49008", 1.4) + line("M3,7.2L7.4,2.5", "#c06820", .7))
    d["it_hook"] = (line("M8,1.4C14,.8 16.6,8 12.6,12.4", DARK, 3.4) + line("M8,1.4C14,.8 16.6,8 12.6,12.4", "#c08c10", 2) + line("M9,1.6C13.4,2 14.8,6.6 12.8,10.4", "#944c10", .8)
                    + line("M.8,2C3,1 5.6,3 7.6,4.6", DARK, 2.8) + line("M.8,2C3,1 5.6,3 7.6,4.6", "#b88410", 1.5)
                    + "".join(line(c, DARK, 3.4) + line(c, "#8c9898", 2) + line(c, "#e0e4e4", .7, 'transform="translate(-.3 -.3)"')
                              for c in ("M7.4,6.2C3.4,3.8 .6,7 1.6,11.2", "M8.2,6.4C13,6.8 13,12.2 8.8,14.6", "M7.6,6.6C7.2,10.4 3.8,11.6 4.6,15"))
                    + circle(7.8, 6, 2, "#c08c10", f'stroke="{DARK}" stroke-width=".8"') + circle(7.4, 5.6, .7, "#f8e080"))
    d["hourglass"], d["hourglass_off"] = hourglass(True), hourglass(False)
    up = lambda x, y, c, k=1: path(f"M{x},{y}L{x - 8.6 * k},{y + 7.2 * k}H{x - 5 * k}V{y + 11 * k}H{x + 5 * k}V{y + 7.2 * k}H{x + 8.6 * k}Z", c, f'stroke="{c}" stroke-width=".5" stroke-linejoin="round"')
    d["wheel"] = ('<clipPath id="wh"><path d="M5.6,26V22A18.4,18.4 0 0 1 42.4,22V26Z"/></clipPath>' + path("M4.8,28V22A19.2,19.2 0 0 1 43.2,22V28Z", "#000") + '<g clip-path="url(#wh)">' + rect(4, 0, 40, 30, "#98d0b8")
                  + circle(24, 24.4, 17, "#dcf0e4") + circle(24, 27, 15.6, "#c0e0d0") + up(24, 7.6, "#184458") + rect(4, 20, 40, 9, "#285c64")
                  + "".join(rect(x, y, 1, 1, "#c0e0d0", .2) for x, y in ((12, 21), (14, 22), (15, 21), (17, 22), (18, 21), (30, 21), (32, 22), (33, 21), (35, 22), (29, 22))) + "</g>")
    d["wheel_off"] = (circle(32, 24, 23.4, DARK) + circle(32, 24, 22.6, "#dc8c4c") + circle(32, 24, 21.4, "#5c3004") + circle(32, 24, 20.2, "#8c4800") + circle(32.8, 25.4, 18.4, "#a85c04")
                      + up(32, 8, "#442804") + rect(12, 20, 30, 8, "#442804") + "".join(rect(x, y, 1, 1, "#8c4800", .2) for x, y in ((20, 21), (22, 22), (23, 21), (25, 22), (26, 21)))
                      + path("M9.6,28V17.2H7.2C4,18.6 1.6,21 .6,28Z", DARK) + path("M8.8,28V18.2H7.4C4.8,19.4 2.6,21.6 1.6,28Z", BRASS[0]) + path("M8.8,28V18.2H8C7,20 6,24 6,28Z", BRASS[1]) + line("M4,21.8L5.6,20.2", "#fff", .9))
    d["route"] = ('<clipPath id="rt"><path d="M52,2H6C3,2 .4,5 .4,8V28H52Z"/></clipPath><g clip-path="url(#rt)">' + planks(48, 24) + path("M52,2H6C3,2 .4,5 .4,8V28H2.6V8.6C2.6,6.6 4.4,4.6 6.4,4.6H52Z", "#dc9068")
                  + path("M52,2H6C3,2 .4,5 .4,8V28", "none", 'stroke="#000" stroke-width="1.6"') + line("M4,21.6C10,19 14,23 20,20.8S30,23.6 40,21S46,18 52,17.6", "#3c94d8", 3) + line("M4,21.4C10,18.8 14,22.8 20,20.6S30,23.4 40,20.8S46,17.8 52,17.4", "#a8dcf8", 1.3) + "</g>"
                  + path("M25,3.4L26.8,4.4V11H24Z", "#402800") + inked("M16,3.6C18,.6 21,0 22.8,.9C24.6,2 24.9,5 24.5,8C23,11 20,13 17,13.4C14.6,14 12.6,14.6 10.6,15.6C11,11.4 13.4,7 16,3.6Z", "#fff", "#0484c8", 1.1)
                  + path("M24.1,7.8C23,11 20,12.8 17,13L11,15.2C14.6,11.6 20,9.4 24.1,7.8Z", "#a0d8f4") + line("M18.6,3.6C18.2,5.4 18,7 17.4,8.8M21.8,4.6L20,5.8", "#84c4e8", .8)
                  + line("M15,3.4L8.6,16.2", DARK, 3) + path("M14.2,2.9L15.8,3.7L9.7,16.4L6.9,15.6Z", "#98002c") + path("M14.2,2.9L15,3.3L8.9,16.2L6.9,15.6Z", "#f01050") + path("M6.8,15.4L9.8,16.4L6.4,20.4Z", "#000") + text("Route", 14.8, 44, 18.6, 11.4, "#000", "#fff", 2.6))
    hearts = ("#00a850", "#04cc58", "#50fc88")
    d["ship_heart_a"] = ship_heart(3.1, 4.1, 8.8, 7.9, True, hearts)
    d["ship_heart_b"] = ship_heart(2, 3, 11, 9.8, False, ("#00a850", "#04c054", "#40ec78"))
    d["ship_heart_c"] = ship_heart(2, 3, 11, 9.8, False, ("#00a850", "#28e06c", "#50fc88"))
    d["gem_off"], d["gem_a"], d["gem_b"] = diamond(None), diamond(("#e09c14", "#f0dc38")), diamond(("#f0dc38", "#e09c14"))
    on, off = ("#64e8d0", "#009868", "#c0fffc", "#402804", "#fff"), ("#a85800", "#8c4800", "#d87c3c", "#402804", "#dca080")
    d["go"], d["go_off"], d["stop_off"] = button("Go", 9.6, 22, on), button("Go", 9.6, 22, off), button("Stop", 5.4, 27, off, 12.3, 9.2)
    d["horn"] = (rect(6.2, 8, 3.6, 5, "#000") + rect(7.1, 8, 1.8, 5, BRASS[1]) + rect(.8, 5, 14.4, 3, "#000", 1) + rect(1.4, 5.7, 13.2, 1.6, BRASS[1], .7) + rect(4, 4, 8, 6, "#000", 1.2)
                 + rect(4.9, 4.9, 6.2, 4.2, BRASS[1], .7) + rect(4.9, 4.9, 6.2, 1.5, BRASS[0], .7) + line("M5.6,5.5H7", "#fff", .7)
                 + path("M0,18V14.4C0,12.8 1.4,12 3,12H13C14.6,12 16,12.8 16,14.4V18Z", "#000") + path("M1,18V14.6C1,13.4 2,12.8 3.2,12.8H12.8C14,12.8 15,13.4 15,14.6V18Z", BRASS[1]) + line("M2,13.9H11", BRASS[0], 1) + line("M2.2,13.7H4", "#fff", .7))
    d["post_a"] = (rect(1, 6, 4, 13, "#000") + rect(1.9, 6, 2.2, 13, BRASS[1]) + rect(1.9, 6, 1.1, 13, BRASS[0]) + rect(5.2, .8, 2.8, 6.8, "#000", .7) + rect(5.9, 1.7, 1.2, 5, BRASS[1], .4)
                   + rect(0, 0, 6, 8.8, "#000", 1) + rect(.9, .9, 4.2, 7, BRASS[2], .5) + rect(.9, .9, 4.2, 3.6, BRASS[0], .5) + rect(.9, 4.2, 4.2, 1.2, BRASS[1]))
    d["pipe_a"] = inked("M1,.4H5.4L7,3.6L5.4,7.6H2L1,6Z", BRASS[1], "#000", 1.1) + path("M1.4,.8H4.8L5.6,3.2L3.8,5.6L1.6,5.4Z", BRASS[0]) + line("M2.5,1.4V3.8", "#fff", .9)
    d["pipe_b"] = rect(0, -3, 5, 14, "#000") + rect(.9, -3, 3.2, 14, BRASS[1]) + rect(.9, -3, 1.5, 14, BRASS[0]) + rect(3.2, -3, .9, 14, BRASS[2])
    d["pipe_c"] = tube("M12,1.6H5.4C3.6,1.6 2.6,3 2.6,4.8V20") + line("M2.4,3.4C2.8,2.2 3.6,1.4 4.8,1.2", "#fff", .8)
    d["pipe_d"] = '<g transform="translate(0 -.2)">' + tube("M36,1.6H4.6C3.2,1.6 2.2,2.8 2.2,4.2V12") + line("M2,3.2C2.4,2 3,1.4 4.2,1.2", "#fff", .8) + "</g>"
    d["deck_a"] = planks(8, 16, 3) + rect(-3, -3, 14, 4, "#000") + rect(-3, 1, 14, 2, "#dca080")
    d["deck_b"], d["deck_c"], d["deck_d"] = deck(8, False), deck(16, False), deck(16, True)
    d["back"] = (rect(3, 5, 26, 26, "#000", 3) + rect(4, 6, 24, 24, "#c8c8c8", 2.2) + path("M4,27V8.2C4,7 5,6 6.2,6H26.4L24,8.6H7L6.4,27.6L4,29Z", "#fff") + rect(6, 8, 20, 19, "#94908c", 1)
                 + inked("M14.6,11.8L6.4,19.4L14.6,27V22.8H20C27.6,22.8 27.6,8.6 20,8.6H16.6V13H19.6C21.4,13 21.4,17 19.6,17H14.6Z", "#f80404", "#840c10", 1) + line("M8.8,19L13.6,14.6", "#ff8080", .7))
    tri = "M1,.9H12L6.5,12.7Z"
    d["mark"] = (path(tri, "#000", 'transform="translate(.9 .5)" stroke="#000" stroke-width="1.7" stroke-linejoin="round"') + path(tri, "#fff", 'stroke="#fff" stroke-width="1.8" stroke-linejoin="round"')
                 + path("M1.9,1.5H11.1L6.5,11.3Z", "#0808f0") + path("M3,2.3H10L6.5,9.6Z", "#84e0f0") + path("M8.6,2.3H10L6.5,9.6L6.2,8.4Z", "#08a8ff"))
    d["times"] = line("M1.8,2.6L5.4,6.2M5.4,2.6L1.8,6.2", "#402810", 3.4) + line("M1.8,2.6L5.4,6.2M5.4,2.6L1.8,6.2", "#fff", 1.2)
    d["off_n0"] = digit(0, "#acacac", "#282820", 12.1, 11)
    return d


def gem(x, y, r):
    """A round red stone in a dark setting: its lower edge darker, a clear light at the upper left."""
    return (circle(x, y, r, "#280808") + circle(x, y, r * .78, "#700404") + circle(x - r * .06, y - r * .1, r * .66, "#e01408")
            + circle(x - r * .16, y - r * .2, r * .42, "#ff5030") + f'<ellipse cx="{x - r * .3:.2f}" cy="{y - r * .36:.2f}" rx="{r * .25:.2f}" ry="{r * .17:.2f}" transform="rotate(-35 {x - r * .3:.2f} {y - r * .36:.2f})" fill="#fff"/>')


def snake():
    ring = "M6.2,8.2C7.4,4.6 11.6,2.4 15.6,2.6C20,2.9 22.2,6.2 21.6,9.8C21,13 18.4,14.6 15,14.4C12.4,14.4 10.6,13.8 9,14.6C9.2,17.4 12.4,17.6 14.4,18.8C16.2,19.8 16.8,21.4 17.6,22.8"
    head = "M.9,10.2C2,8 4.4,6 7.4,5.6C9.6,6.2 10,8.6 9.4,10.6C8.8,12.4 7.6,13.4 7,14.8C5.2,15.8 3.6,15.4 3,14.4L3.6,12.6L1.4,12.4Z"
    return (line(ring, "#200000", 4.6) + line(ring, "#b82404", 3) + line("M8,5.6C10,3.4 13,2.2 16,2.4C19,2.6 21,4.6 21,7.4M11,14C13,14.4 15.6,14.4 17.6,13.6M10,16.4C11.4,17.4 13.4,17.6 14.8,18.6", "#ff6004", 1.1)
            + line("M16.4,20.6L17.8,23", "#200000", 4.2) + line("M16.4,20.4L17.8,23", "#3c1870", 2.6) + inked(head, "#e04004", "#200000", 1.2) + path("M1.8,10.2C3,8.4 5,6.8 7.4,6.4C8.4,7.4 7,9.6 1.8,10.2Z", "#ff6c08")
            + inked("M5.8,7.6C7.4,6.8 8.8,7.6 8.6,9C7.8,10.4 5.8,10.4 5.4,9.4Z", "#84e40c", "#400800", .5) + line("M7.2,8L6.8,9.6", "#103000", .7) + path("M2.4,12.4L3,14L3.8,12.6ZM4.8,12.8L5.4,14.6L6.2,12.8Z", "#fff8c0") + circle(2.4, 9.9, .35, "#400800"))


def flute():
    """Reed pipes side by side, the longest at the left, under a leather binding with a cord."""
    s = line("M7,19L2,21M28,15.6L30.4,20.4L27,26.6", "#000", 3.4) + line("M6.4,19.2L2,21M29.4,18.4L30.4,20.4L27,26.6", "#20b888", 1.9)
    ends = [27.4, 25.6, 24, 22.4, 21, 19.8]
    tubes = [(6.6 + 3.5 * i, 13 + i * .35, 5.4 + 3.6 * i, e) for i, e in enumerate(ends)]
    for a, b, c, e in tubes:
        s += line(f"M{a},{b}L{c},{e}", "#000", 5.2)
    for a, b, c, e in tubes:
        s += line(f"M{a},{b}L{c},{e}", "#c4680c", 3.4) + line(f"M{a - .6},{b}L{c - .6},{e}", "#f8b464", 1.2)
        s += line(f"M{c - .9},{e - .6}L{c + .9},{e - .3}", "#20b888" if e > 25 else "#743c08", 1.1)
    s += inked("M4.6,9.6C5,7 8,6.4 11,7L25,8.6C28.4,9 30.6,10.6 30.2,13.2C29.8,15.8 27,16.6 23.4,16.2L9,14.8C5.6,14.4 4.2,12.2 4.6,9.6Z", "#743c08", "#000", 1.4)
    s += path("M10,8L25,9.6C26.4,10.4 26.2,12 24.8,12.2L11,10.8C9.8,10 9.4,8.8 10,8Z", "#d47c24") + path("M11,8.3L24.4,9.8C25,10.2 25,10.8 24.6,11L12,9.8C11.2,9.4 10.8,8.8 11,8.3Z", "#fcdca0")
    return s + line("M14.6,8.6L15,11M18.4,9L18.8,11.4M22,9.4L22.4,11.8", "#a4602c", .7) + line("M8,13L25.6,14.6", "#4c2404", .9)


def st():
    from drawings import st as base  # (its panels)
    b = base.parts
    d = {}
    ink = "#181818"
    # (a bow's arm: its steel end rolled up, the gold, the hook the string goes through)
    arm = "M-6.4,-2.4H-2.2L-1.6,-2.7H2.4C3.4,-2.7 4,-1.8 4.2,.3C4.5,1.1 5,1 5.2,.1L5.6,-1.4L6.9,-1.6V2.4C5.8,3.6 3.8,3.4 2.7,2L1.8,0H-1.7C-1.7,1.6 -2.1,2.6 -3.2,3.1L-6.4,3.3Z"
    steel = lambda t: (f'<g transform="{t}">' + inked(arm, "#8c8c8c", ink, 1.3) + path("M-2,-2.7H2.4C3.2,-2.7 3.6,-2 3.8,-.6L2.4,.8L1.8,0H-2Z", "#e07c04") + path("M-2,-1H2.2L2.6,.6L1.8,0H-2Z", "#b05018") + line("M-1.6,-1.8H1.8", "#ffc408", .9)
                       + path("M-6.2,-2.2H-2.3V-.6H-4.9V3H-6.2Z", "#dcdcdc") + line("M-3.4,-.2C-2.4,1.4 -3,2.6 -4,2.2V.8", "#606060", .7) + path("M2.6,-2.6C3.6,-2.2 3.9,-1.2 4.2,.3L3.2,.9Z", "#fff") + line("M3.6,1.8C4.6,2.6 5.6,2.4 6.2,1.6V-.8", "#dcdcdc", .7) + "</g>")
    d["it_bow2"] = (line("M19.9,6V14C19.6,17.4 17,19.8 14,19.8H5", ink, 2.6) + line("M19.6,6V14C19.2,17 16.6,19.4 14,19.5H5", "#f8f8f8", .8) + steel("translate(15.4 5)") + steel("matrix(0 1 1 0 3.7 15.9)")
                    + line("M5.4,5L16.8,17.4", ink, 3.4) + line("M5.6,5.2L16.4,17", "#a84c14", 1.9) + line("M6,5.2L15.8,16", "#f0a808", .8) + inked("M13.4,15.6L17,13.8L19,15.4L16.2,19.4L14.6,18.4Z", "#6c3028", ink, .9)
                    + inked("M.8,1.2L3,2.4L7,1.2V6.6L5.4,8L.8,7.2L2,4Z", "#686868", ink, 1.3) + path("M1.2,1.6L3,2.6L6.6,1.6L5.6,5.6L3.4,4.2Z", "#e4e4e4") + line("M3.2,3.4L4.8,5", "#a8f000", .9))
    d["it_boomerang"] = (path("M5,1.2C6.2,.6 7.2,1.6 7,3L6.6,14.2L20.6,13.8C22.8,14 23.4,15.4 22.2,16.6C19,19.4 12,21.2 5.4,21.4C2.6,21.4 1.4,19 1.8,16C2.2,11 3.4,5 5,1.2Z", "#000", 'transform="translate(.6 .4)" stroke="#000" stroke-width="1.6" stroke-linejoin="round"')
                         + path("M5,1.2C6.2,.6 7.2,1.6 7,3L6.6,14.2L20.6,13.8C22.8,14 23.4,15.4 22.2,16.6C19,19.4 12,21.2 5.4,21.4C2.6,21.4 1.4,19 1.8,16C2.2,11 3.4,5 5,1.2Z", "#f07808")
                         + path("M4.4,5.4H6.2L5.8,11L2.8,11.2ZM10.6,14.6L19.4,14.2L18.6,16.4L10.8,17.8Z", "#fff000") + path("M5,1.2C6.2,.6 7.2,1.6 7,3L6.9,5H4C4.2,3.6 4.6,2.2 5,1.2ZM19.6,13.8H20.6C22.8,14 23.4,15.4 22.2,16.6L19,18.4Z", "#b8c4c4")
                         + path("M2.4,11.4L6.8,11.2V14.2L10.2,14V20.6L6,21.3L4.4,18.4L1.8,17Z", "#c4cccc") + line("M3.4,12.4L5.4,12.2M7.4,18.6L9,18.2", "#fff", .9) + gem(4.5, 15.8, 2.3))
    # the Whirlwind: three broad leaves, each with a curl in it (drawn 32 pixels wide)
    leaf = "M5,-14C8.5,-14.8 13,-14.4 14.5,-12C15.5,-9.6 14.9,-6.2 12.9,-3.6C10.5,-.6 5.5,.8 .3,0C-1.3,-3 -1.5,-6.6 -.1,-9.2C1.1,-11.6 2.9,-13.4 5,-14Z"
    frond = lambda t: (f'<g transform="{t}">' + path(leaf, "#000", 'stroke="#000" stroke-width="2" stroke-linejoin="round" transform="translate(.5 .5)"') + path(leaf, "#046404")
                       + path("M4.6,-12.8C7.6,-13.7 11.4,-13.2 11.8,-11.2C11.8,-9.8 10,-9.5 8.4,-9.5C10.4,-7.8 10,-4.6 7.8,-2.8C5.4,-1 2.6,-.8 1,-1.3C-.2,-4 -.4,-7 .7,-9.2C1.6,-11 2.9,-12.2 4.6,-12.8Z", "#1ce0ac")
                       + path("M9.4,-7.6C10,-5.2 8.4,-3 6.4,-2C4.6,-1 2.4,-.9 1,-1.3C3.6,-2 6.2,-3.2 7,-5.2C7.4,-6.4 7.2,-7.4 6.8,-8.2Z", "#22b088")
                       + line("M9.8,-10.2C6.6,-10.8 3.4,-9.4 3.1,-6.6C3.1,-4.4 5.8,-4.2 6.2,-6.2", "#046404", 1.2) + line("M-.3,-5.8C-.1,-9.2 1.8,-11.8 4.6,-12.8", "#88e40c", 1) + line("M7,-13.5C8.6,-13.7 10,-13.5 11,-13", "#88e40c", 1) + "</g>")
    d["it_leaf"] = ('<g transform="scale(.75)">' + line("M13.6,14.8L18,17.6M22.4,15.4L19.8,20.4L23.4,21.4V24.4L22,30M23.4,20.6L26.6,18.4", "#000", 4.6) + line("M22.4,15.4L19.8,20.4L23.4,21.2V24.4L22,29.8M23.4,20.6L26.6,18.4", "#c4600a", 2.6)
                    + line("M21.4,16.6L19.8,19.8M22.2,25.6L21.4,28.8", "#ffdc9c", 1) + frond("matrix(.93 0 0 .95 16 14.8)") + frond("matrix(-.8 .06 .06 .84 12.8 15.6)") + frond("matrix(-.45 .62 -.62 -.45 12.8 17.2)")
                    + path("M11.4,13L15.6,12.8L16,16L12.4,16.8L10.8,15Z", "#c4600a", 'stroke="#000" stroke-width=".9" stroke-linejoin="round"') + line("M11.6,14L13,13.4", "#f09830", .9) + "</g>")
    skull = "M5.4,4.6C6.4,1.6 10,.8 12.8,1.6L12,3.8C14.4,4 16,5.4 16.4,7.4C17,9.4 16.8,10.4 18,10.4C19.4,9.8 19.2,6 20.4,4.6C23,5.6 23.4,10 21.4,12.2C19.6,14.2 17.4,14 16,13.6C15,16.4 12.2,17.4 9.4,16.6L5,13.4C3.6,10.6 4.4,7 5.4,4.6Z"
    d["it_wand"] = (line("M8.8,14.8L1.8,22.4", "#200000", 4.2) + line("M8.8,14.8L2.2,22", "#3c1870", 2.4) + line("M6.4,17L4.6,19", "#84e40c", 1.6) + line("M2.6,21.4L1.8,22.2", "#c4bc48", 1.8) + inked(skull, "#94942c", "#200000", 1.6)
                    + path("M6.2,5.2C7.2,2.8 9.6,1.8 12,2.2L10.8,4.4C13.6,4.4 15.4,6 15.4,8L9.4,6.8L6,9Z", "#c4bc48") + path("M20.4,5.6C22,7 22,9.6 20.6,11.2C19.4,12.4 18,12.6 17,12.2C19.4,11.4 20,8.4 20.4,5.6Z", "#e8e070")
                    + "".join(circle(x, y, 1.6, "#fff", 'stroke="#483c10" stroke-width=".6"') + circle(x + .2, y + .1, .75, "#200000") for x, y in ((7.6, 7.6), (13.4, 10.4))) + line("M8.6,3.4L10.6,3", "#fff", .8)
                    + inked("M7,11.4L12.4,14.6L10.8,15.8L6.6,13.2Z", "#483c10", "#200000", .4) + path("M8,12L8.6,13.6L9.4,12.8ZM10,13.2L10.6,14.8L11.4,14Z", "#fff"))
    d["it_whip"] = snake()
    d["it_whip_big"] = f'<g transform="translate(-.6 -1.4) scale(1.39)">{snake()}</g>'
    d["it_flute"] = flute()
    d["flute_shine"] = line("M1.2,6.4L4.4,4", "#200000", 3) + line("M1.2,6.2L3,5", "#a058ff", 2) + line("M3.4,4.4L5,3.4", "#b8b43c", 1.8) + line("M1.2,6L2.2,5.4", "#d8ccff", .8) + line("M13,2L15,.8", "#200000", 3) + line("M13,1.6L15,.6", "#a058ff", 2) + line("M13.4,1.2L14.6,.7", "#d8ccff", .8)
    flask = "M6,5.4H10C10.4,6.4 11.4,7 12.8,7C14.4,7.4 14.6,9.8 12.6,11C11.4,11.4 10.6,11.6 10.4,12C12.8,13 14.2,15 14,17.6C13.6,20 11.6,20.8 8,20.8S2.4,20 2,17.6C1.8,15 3.2,13 5.6,12C5.4,11.6 4.6,11.4 3.4,11C1.4,9.8 1.6,7.4 3.2,7C4.6,7 5.6,6.4 6,5.4Z"
    d["it_flask"] = (path(flask, ink, f'transform="translate(.8 .7)" stroke="{ink}" stroke-width="1" stroke-linejoin="round"') + inked(flask, "#a4a4a4", ink, .8) + path("M7,6.2H9.2L9.4,12.4C11.6,13.6 13,15 13,17C10.6,15.6 5.4,15.6 3,17C3,15 4.6,13.4 6.6,12.4Z", "#c8c8c8")
                     + path("M3.2,16.8C5.4,15.4 10.6,15.4 12.8,16.8C12.6,19 11,19.6 8,19.6S3.4,19 3.2,16.8Z", "#646464") + circle(3.6, 8.7, .8, ink) + circle(12.4, 8.7, .8, ink) + line("M5,14.4L6.8,12.8M7.2,7.4V10", "#fff", .9)
                     + inked("M6,3C5.6,1.8 6.8,.8 7.8,.8S10,1.8 9.8,3L9.2,5.2H6.4Z", "#e07c08", ink, .5) + path("M6.6,3.4C6.4,2.4 7,1.6 7.8,1.6L8.2,4.6H7Z", "#fff0a0"))
    drop = "M6.8,.2H9.6C10,1.8 12,3 12.4,5C12.6,7 10.6,7.6 7.8,7.6S3.2,7 3.2,5.2C3.4,3.2 6.4,2 6.8,.2Z"
    for n, dark, light in (("liquid_y", "#ff8c04", "#ffd400"), ("liquid_p", "#3c1870", "#a058ff")):
        d[n] = path(drop, dark) + path("M7,.6H8.2C8.4,3.4 6.8,5.4 3.8,6.2C3.2,3.8 6.6,2.8 7,.6Z", light) + f'<ellipse cx="5.4" cy="4" rx=".7" ry="1.2" fill="#fff" transform="rotate(35 5.4 4)"/>'
    d["watch"] = (rect(7.4, 2.4, 3.4, 3.6, "#7c5010", .4, 'stroke="#000" stroke-width="1.4"') + rect(8, 3.6, 2.2, 2, "#b88c08") + rect(6.6, .8, 5.4, 3, "#c89c10", 1.2, 'stroke="#000" stroke-width="1.2"') + line("M8,1.8H9.8", "#f0dc90", .8)
                  + circle(8.2, 13, 7.6, "#000") + circle(7.9, 12.8, 6.9, "#7c4c1c") + circle(7.6, 12.5, 6.6, "#c09808") + circle(7.8, 12.8, 4.9, "#744824") + circle(7.8, 12.8, 4.3, "#fff8ec")
                  + path("M8,8.6L9,12.4L7.4,13.4L6.6,12.4Z", "#e02430") + path("M7.4,13.4L9,12.4L11,15.4Z", "#744824") + line("M3,9.2C3.6,8 4.6,7.2 5.8,6.8", "#f0dc90", .9))
    teal = [("#00a898", "#04c0b0", "#34f0e8"), ("#00a090", "#04b8a8", "#34e8e0"), ("#009080", "#04b8a8", "#60d8c8"), ("#009484", "#10d0c4", "#34f0e8")]
    for n, c, x, y, w, hh in (("a", teal[0], 2.9, 4.6, 9.4, 7.9), ("b", teal[1], 2.2, 4.2, 10.8, 8.9), ("c", teal[2], 3.4, 5, 8.4, 7.2), ("d", teal[3], 2, 3.6, 11.2, 9.8)):
        d["train_heart_" + n] = b["heart"](x, y, w, hh, c)
    d["train_heart_off"] = b["heart"](2.4, 4.2, 10.4, 8.8, ("#4c4c54", "#444450", "#3c3c48"), False)
    d["route_label"] = f'<g transform="translate(0 1.2)">{text("Route", 1.4, 22.6, 11.4, 11, "#702c18", "#702c18", 2.6)}</g>' + text("Route", 1.4, 22.6, 11.4, 11, "#fff", "#000", 2.6)
    tab = (path("M-3,2H27C29.6,2 31,3.6 31,6V28H-3Z", "#000", 'stroke="#000" stroke-width="2"') + path("M-3,2.8H26.6C29,2.8 30.4,4.4 30.4,6.4V28H-3Z", "#f8a408") + path("M-3,3.8H26.4C28.4,3.8 29.4,5 29.4,6.8V28H-3Z", "#702c18"))
    face = ('<clipPath id="ro"><path d="M-3,3.8H26.4C28.4,3.8 29.4,5 29.4,6.8V24H-3Z"/></clipPath><g clip-path="url(#ro)"><ellipse cx="14.6" cy="15" rx="12.8" ry="10.2" fill="#b04410"/><ellipse cx="14.8" cy="15.2" rx="12" ry="9.5" fill="#ff840c"/>'
                  + path("M3,18.4C8,16.6 12,20 17,18.4S24,17.8 26.8,18.4L26,20.4C22,19.6 20,20.8 16,20.4S8,19.4 4,20.8Z", "#ffa41c") + "</g>"
                  + inked("M5,17.4C6,10.4 12,3.4 22.8,1C23.4,3.4 22,5.6 20.6,6.6L21.4,7.6C19.4,9.8 17,10.4 15.8,10.4L16.2,11.8C13,14.2 9.4,14.4 7,15.6L2.6,20.4Z", "#f4f4f4", "#000", 1.7)
                  + path("M20.6,6.6L21.4,7.6C19.4,9.8 17,10.4 15.8,10.4L16.2,11.8C13,14.2 9.4,14.4 7,15.6C10,11 15,7.6 20.6,6.6Z", "#c4c4c4") + line("M4,18.6C8,11.6 13.4,6 20.4,2.8", "#808080", .7))
    d["route"], d["route_l"] = tab + face, f'<g transform="matrix(-1 0 0 1 32 0)">{tab}</g>' + face.replace("M-3,3.8H26.4C28.4,3.8 29.4,5 29.4,6.8V24H-3Z", "M35,3.8H5.6C3.6,3.8 2.6,5 2.6,6.8V24H35Z")
    d["green_bar"] = b["panel"](64, ("#308804", "#90e004", "#7ccc04"), 62, "#e07c08")
    d["wood_bar"] = b["wood"](64)
    tri = "M1.6,1.8H14L7.8,14Z"
    d["mark"] = (path(tri, "#303030", 'transform="translate(.9 .5)" stroke="#303030" stroke-width="1.8" stroke-linejoin="round"') + path(tri, "#fff", 'stroke="#fff" stroke-width="2" stroke-linejoin="round"')
                 + path("M1.8,2H13.8L7.8,13.4Z", "#ff5c04") + path("M1.8,2H13.8L12.4,3.4H3.6Z", "#ffb848") + path("M13.8,2L7.8,13.4L7.6,11.6L12.4,3.4Z", "#e02404"))
    # (only the y has a piece below the line of the others, from x 32 on: the rest ends, outline and all, above it)
    d["put_away"] = text("Put Awa", 1.3, 32.2, 6.8, 7.1, "#fff", "#000", 2.2) + text("y", 33.2, 38.2, 6.8, 7.1, "#fff", "#000", 2.2)
    # (its quarters slide over each other by two pixels: round when it is 46 wide, as it mostly is, and nearly so at 48)
    d["ring_big"] = circle(23, 23, 22.8, "#000") + circle(23, 23, 21.9, "#fff") + circle(23, 23, 18.7, "#ffff60") + circle(23, 23, 18.1, "#ffc404") + circle(23, 23, 12.6, "#ff7c04")
    d["no"] = line("M2.8,2.8L13.8,13.8", "#b4083c", 4.4, 'style="stroke-linecap:butt"')
    return d
