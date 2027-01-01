"""The places on the maps (villages, temples, houses), and the smaller signs beside them."""
import re

from drawings import circle, line, path, rect
from icons import inked
from maps import INK, ellipse, group

BARK = "#301800"
r = 'stroke-linejoin="round"'


def dome(x0, x1, top, base, fill, ink=BARK, width=1.2):
    m = (x0 + x1) / 2
    return inked(f"M{x0},{base}C{x0},{(top + base) / 2} {x0 + (m - x0) * .4},{top} {m},{top}S{x1},{(top + base) / 2} {x1},{base}Z", fill, ink, width)


def door(x, base, w, h, c=BARK, rim=None):
    d = f"M{x - w / 2},{base}V{base - h + w / 2}A{w / 2},{w / 2} 0 0 1 {x + w / 2},{base - h + w / 2}V{base}Z"
    return path(d, c, f'stroke="{rim}" stroke-width="1"' if rim else "")


def spire(x, w, top, base, dark, light, ink=BARK):
    return inked(f"M{x},{top}L{x + w},{base}H{x - w}Z", dark, ink, 1.2) + path(f"M{x - .3},{top + 1.6}L{x - w + 1},{base - .5}H{x - .3}Z", light)


def crystal(x, y, w, h, turn, ink=None):
    s = f'<g transform="translate({x} {y}) rotate({turn})">' + path(f"M0,{-h / 2}L{w / 2},{-h / 4}V{h / 4}L0,{h / 2}L{-w / 2},{h / 4}V{-h / 4}Z", "#80a8f0", f'stroke="{ink or "#8070cc"}" stroke-width="1" {r}')
    return s + path(f"M0,{-h / 2}L{-w / 2},{-h / 4}V{h / 4}L{-w * .1},{h * .3}Z", "#d8fcff") + path(f"M{w * .12},{-h * .3}L{w / 2},{-h / 4}V{h / 4}L0,{h / 2}Z", "#8070cc") + "</g>"


def palm(x, base, k=1):
    return group(line("M0,0C-.6,-3 .4,-5 1.4,-7", BARK, 2.6) + line("M0,0C-.6,-3 .4,-5 1.4,-7", "#c88018", 1.4)
                 + "".join(inked(d, c, "#20480c", .7) for d, c in (("M1.4,-7C-1,-10.4 -4,-9 -4.8,-5.6C-2.8,-7.4 -.8,-7.6 1.4,-7Z", "#48b810"), ("M1.4,-7C2,-11 5.4,-11 7,-8C5,-8.4 3,-8 1.4,-7Z", "#70d818"), ("M1.4,-7C4,-8 6.6,-6 6.6,-3C5,-5 3.4,-6.2 1.4,-7Z", "#48b810"))), x, base, k)


def hut(x, base, w, h, roof, light, wall="#f4f0d8"):
    """A house with a round roof."""
    return inked(f"M{x - w * .4},{base}V{base - h * .5}H{x + w * .4}V{base}Z", wall, BARK, 1) + dome(x - w / 2, x + w / 2, base - h, base - h * .4, roof, BARK, 1.1) + path(f"M{x - w * .36},{base - h * .5}C{x - w * .34},{base - h * .8} {x - w * .16},{base - h * .92} {x},{base - h * .92}C{x - w * .14},{base - h * .8} {x - w * .2},{base - h * .7} {x - w * .2},{base - h * .5}Z", light) + door(x, base, w * .22, h * .36)


def places():
    d = {}
    green = ("#407454", "#68a880", "#90d0a4")
    d["lm_tower"] = (ellipse(16, 31.5, 15, 11, green[0]) + "".join(path(p, green[1]) for p in ("M4,25.6C6.4,24.4 9,26.4 9,31C9,33.6 7.6,36 5.6,36C1.4,33.4 1.4,28.4 4,25.6Z", "M28,25.6C25.6,24.4 23,26.4 23,31C23,33.6 24.4,36 26.4,36C30.6,33.4 30.6,28.4 28,25.6Z", "M9.4,39.4C11,35.6 21,35.6 22.6,39.4C19,41.8 13,41.8 9.4,39.4Z"))
                     + inked("M11,19H21L19.8,30L16,33.6L12.2,30Z", "#c4a468", BARK, 1.3) + path("M12,19.6H16V32.4L13,29.6Z", "#f0dca0") + line("M18.4,21V30M14,21V29.6", "#a08040", .8) + circle(16, 32, 1.1, "#f0d820")
                     + inked("M6.6,16C7,13 9,10.4 10.8,9.6H21.2C23,10.4 25,13 25.4,16C23,19 9,19 6.6,16Z", green[0], BARK, 1.3) + "".join(rect(x, 9.4, 2, 7, "#e8e0d0", .7) for x in (8, 11.6, 18.4, 22))
                     + inked("M16,1.2C18,6 21,9 21,13C19.4,15 12.6,15 11,13C11,9 14,6 16,1.2Z", "#86644c", BARK, 1.3) + path("M16,2.4C15,6.4 12.4,9.4 12.2,12.8C13.2,13.6 14.4,13.8 15.4,13.8Z", "#c0a084") + path("M16.4,3C18.4,7 20.2,9.6 20.2,12.6C19,13.4 18.4,13.6 17.8,13.6Z", "#5c3828"))
    d["lm_forest"] = (inked("M10,30.4L11.4,24H21.6L23,30.4H19.6L18.4,27.8H14.6L13.4,30.4Z", "#dcc084", BARK, 1.2) + path("M11.6,25H21.4L21.8,26.6H11.2Z", "#fcf0b8") + inked("M14,24C15,21.6 14.6,20 14,18.6H19C18.4,20 18.4,21.6 19.4,24Z", "#e0b828", BARK, 1)
                      + inked("M3,17.4C2.4,13 6.6,11.6 8.6,10.8C5,7.8 8,2.6 12,2.8C15,3 16.2,5 16.4,6.8C20,4.6 26.6,6 27,11C27.6,17 21,19.4 16.6,19.2C13,22 4.4,22.6 3,17.4Z", green[0], BARK, 1.5)
                      + path("M4.4,16.6C4.6,14 8,12.8 10.6,12.4C14,12 17,10.6 20,11C23,11.4 22,14.8 18.6,15.8C14,17.2 6,19.6 4.4,16.6Z", green[2]) + path("M7.6,8C7.4,5.4 9.6,3.8 12,4C14.4,4.4 15.4,6.4 15,8.6C13,10.4 8.4,10.6 7.6,8Z", green[1]) + path("M8.4,6.8C8.6,5.2 10,4.6 11.4,4.8C10.6,6.2 9.6,7.2 8.4,6.8Z", "#a0fcdc") + path("M17.6,8.4C20,6.8 24.6,7.6 25.4,10C23.6,10 20,9.6 17.6,8.4Z", green[2]))
    d["lm_ice"] = (crystal(9.6, 7.4, 6, 14, -8) + crystal(5, 15, 6.4, 12, -28) + crystal(26.6, 15.4, 6.4, 12, 28) + inked("M6,29.4L7,22.4L16,13L25,22.4L26,29.4Z", "#fff", BARK, 1.3) + path("M7.6,22.6L16,14L24.4,22.6L23.6,24.6L16,19.4L8.4,24.6Z", green[1], f'stroke="{green[0]}" stroke-width=".8"')
                   + inked("M10,14.6C10,11 12.6,9.6 16,9.6S21.6,11 21,14.6C20,16 12,16 10,14.6Z", green[0], BARK, 1.2) + circle(17, 11.8, 1.7, BARK) + path("M16,4.4L17.4,9.4H14.6Z", "#f0d020", f'stroke="{BARK}" stroke-width=".8"') + rect(2.6, 26.4, 2.6, 5.4, "#fff", .4, f'stroke="{BARK}" stroke-width=".9"') + rect(26.8, 26.4, 2.6, 5.4, "#fff", .4, f'stroke="{BARK}" stroke-width=".9"')
                   + rect(4.6, 28.4, 22.8, 1.8, green[0]) + door(16, 32, 4, 5) + path("M8,31.6L9,27L12.6,24.4L12.8,31.6ZM24,31.6L23,27L19.4,24.4L19.2,31.6Z", "#e4e8d8"))
    d["lm_water"] = (path("M1.6,21.6C5,19.6 8,22.4 11,21S17,22.6 20,21.2S26,22 30.4,20.8", "none", 'stroke="#a0e8f0" stroke-width="2.6" stroke-linecap="round"') + line("M2.4,22C6,20.6 9,23 12,21.8S18,23 21,21.8S27,22.4 29.6,21.6", "#fff", 1.1)
                     + inked("M3,20.4C3,12 3.6,7.4 8,4.6L8.6,2H12V4H20V1.2H24.4L24.6,4.6C28.6,7.4 29.4,12 29.2,20H26.4C26,14.6 24,10.4 20.8,8.6H11.6C8.4,10.4 6.6,15 5.8,20.4Z", "#a07850", BARK, 1.3) + path("M4.4,17C4.8,11.4 6.4,8 9.4,6.4H14C10,7.4 6.6,10.6 5.6,17Z", "#dcd4bc")
                     + inked("M7.6,19.4C8,14 11,11.4 16,11.4S24,14 24.6,19.4C20,21 12,21 7.6,19.4Z", "#a8b820", BARK, 1.1) + ellipse(16, 10.4, 6.4, 3.6, "#e4dcc8", f'stroke="{BARK}" stroke-width="1"') + ellipse(16, 9.6, 4.2, 1.9, "#80a8f0", 'stroke="#8070cc" stroke-width=".7"') + path("M13,15.6H19L20,19.8H12Z", "#c09c84", f'stroke="{BARK}" stroke-width=".7"'))
    d["lm_fire"] = (inked("M3.4,22C2,18 3.4,14.6 6.4,13L9,8.6L16,3L22,6L24.4,11C28,12.6 29.6,18 28,21.6L24.4,23.6H7.4Z", "#988884", BARK, 1.5) + path("M5.6,14L9.6,8.8L16,3.6L21.6,6.6L24,11.4L26.4,13.4C24.6,16.6 23,12.6 21,13S18.4,10.4 16,11S13,15 11,13.4S8,17.4 5.6,14Z", "#e84010") + path("M8.6,12L13,7L16.4,4.6L20.4,8.4L18.4,9.4L16,7.8L13.6,10.6L11,10Z", "#ff9c10") + path("M22,14.6L24.6,13L25.4,16.4L23.4,18Z", "#ffc820")
                    + inked("M11.6,23.8V14.6L14,12.6H18.4L20.8,14.6V23.8Z", "#a8a0a0", "#5c4c4c", .9) + rect(14.4, 15, 3.6, 2.4, "#dcd8d8", .5) + door(16.2, 23.8, 3.6, 4.4))
    d["lm_sand"] = (inked("M5,15.4C6,8 9.6,2 16,2S26.6,8 28.4,15.4Z", "#b08838", BARK, 1.4) + path("M6.2,14.8C7,8.6 10,3 15.6,2.8C12,5.4 9.4,9.6 8.6,14.8Z", "#e0c060") + path("M16,2.8C20,4 23.4,9.6 24,14.8H27C26,8.6 22.4,3 16,2.8Z", "#886414") + line("M16,3.4L11.4,14.8M16.4,3.4L21.2,14.8", "#f0dc90", 1.1) + rect(14, 8, 1.9, 7.4, "#e8c848", .4) + rect(18, 8, 1.9, 7.4, "#e8c848", .4) + door(16.9, 15.4, 2.2, 4.4))
    d["lm_dark"] = (line("M6,20V28M26.6,20V28", INK, 2) + inked("M10,24H22.4V28.6H10Z", "#74644c", INK, 1) + ellipse(16.4, 18, 11, 5.8, green[0], f'stroke="{INK}" stroke-width="1"') + ellipse(16.4, 17.4, 9.6, 4.4, green[2]) + inked("M9,18.6V8L11.4,4L12.4,8L16,1.4L19.8,8L21,4L23.4,8V18.6C20,20.8 12,20.8 9,18.6Z", "#4c5454", INK, 1.4)
                    + path("M10.2,17.6V8.6L11.4,6.4L12.8,10L16,3.4V18.8C13.6,18.8 11.4,18.4 10.2,17.6Z", "#8c9490") + door(16.4, 18, 4.6, 5.6, INK))
    d["lm_castle"] = (path("M6,21H26.4V27C24,29 8,29 6,27Z", "#a8c820") + path("M13,22.4H19V28.4H13Z", "#d0f448") + "".join(circle(x, y, 1, "#ffe048") for x, y in ((8, 24), (10.6, 26), (22, 26), (24.6, 24))) + inked("M5.4,23.4V15H26.8V23.4Z", "#c0a088", BARK, 1.3) + line("M6.4,18.2H25.8", "#fff", 1.4, 'stroke-dasharray="1.6 1.4"')
                      + "".join(rect(x, 9.6, 5, 8, "#a88470", .4, f'stroke="{BARK}" stroke-width="1"') for x in (5.6, 21.6)) + spire(8.1, 3.4, 7, 14, "#7070cc", "#80b8f8") + spire(24.1, 3.4, 7, 14, "#7070cc", "#80b8f8") + rect(12.6, 9, 7, 9.6, "#dcd0c0", .4, f'stroke="{BARK}" stroke-width="1"') + spire(16.1, 4.8, .8, 11, "#7070cc", "#80b8f8")
                      + rect(15.2, 12.4, 1.9, 2.6, "#805c48", .8) + door(16.1, 23.4, 4, 5, "#805c48", BARK) + circle(10.4, 20.8, 1, "#7070cc") + circle(21.8, 20.8, 1, "#7070cc"))
    d["lm_aboda"] = (path("M2,12.6C8,10.4 26,10.4 32,13.4C28,15.8 6,16 2,12.6Z", "#dcecc0") + path("M9.4,5C12,3.8 14.6,5 14.6,8V11H8Z", "#a0c010") + hut(17.4, 8.6, 7.4, 7.6, "#dcecd0", "#fff") + hut(25.6, 9.6, 8, 7.6, "#e85c10", "#ff9428") + hut(17, 14.8, 8.8, 7.8, "#e85c10", "#ff9428") + hut(28, 15, 7.4, 6.6, "#e85c10", "#ff9428"))
    d["lm_aboda.0"] = path("M.6,10.4C2,9.4 7,9.4 8.6,10.6C7.6,12 2,12 .6,10.4Z", "#a0c010", f'stroke="{BARK}" stroke-width=".8"') + palm(4.2, 11, .8)  # the palm, shared with the beach
    d["lm_woods"] = (path("M5,14H27.6L25,20.4H8Z", "#a4d810") + path("M12.6,15.6H20L22,20.6H11Z", "#e0f4b8") + inked("M3.4,11.8C2.6,8 5,4.6 8.6,4.4C10,1.4 14,.8 16,2.2C18.4,.8 22.4,1.8 23.6,4.6C27.6,4.8 29.6,8.4 28.4,12Z", green[0], BARK, 1.3) + path("M4.8,9.4C5.4,6.4 8,5.6 9.6,6C9,8 7,9.8 4.8,9.4ZM23,6.4C25,6 27,7.4 27.4,9.6C25.4,9.8 23.4,8.6 23,6.4Z", green[2])
                     + hut(16.2, 13, 9.6, 10, "#a07c60", "#cca888", "#e0b010") + hut(9.4, 17.4, 7, 8.4, "#80583c", "#b08c70", "#c87c18") + hut(23.4, 17.6, 7, 8.4, "#80583c", "#b08c70", "#c87c18"))
    d["lm_snow"] = (inked("M1.6,20.4C1.6,17.4 5,16.6 7,16.6V12H12L13,8L15,3.6L18,1.4L22,4V15.4C27,16 30,18 30,20.8C28,24 5,24.4 1.6,20.4Z", "#fff", BARK, 1.3) + path("M2.4,20.6C8,22.4 24,22.4 29.4,20.4C28,24 5,24.4 2.4,20.6Z", "#8890e0") + path("M12.6,10.4L15,9.6L18,10.8L21.4,9.6V15.4L18,14.4L14,16.4Z", "#90c4f8")
                    + hut(18.2, 8, 6.4, 6.4, "#e8e0d0", "#fff", "#a8a828") + hut(9.4, 15, 6.4, 6.6, "#f8f8fc", "#fff", "#a8a828") + hut(21.6, 20, 7.4, 7, "#e8e0d0", "#fff", "#a8a828"))
    d["lm_beach"] = (path("M2,18C8,16 26,15 30.6,17C30,20.6 20,22 14,22S3,21 2,18Z", "#e8f8c8") + inked("M13.6,13.6C13.6,8.4 16,7 20.4,7S27.4,8.4 27,13.6Z", "#98c010", BARK, 1.2) + path("M15,11.6C15,9.4 17,8.2 20,8.2C18.6,9.6 17,11 15,11.6Z", "#d0f030") + rect(18, 4.6, 5, 4, "#e8dcd0", .4, f'stroke="{BARK}" stroke-width=".8"') + spire(20.5, 3.4, .6, 5.6, "#7070cc", "#80b8f8")
                     + dome(3, 11.4, 11.6, 18.4, "#98c010") + dome(12, 18.4, 13, 19.6, "#98c010") + dome(21.8, 29.6, 12, 18.6, "#98c010") + path("M4.4,15.6C4.8,13.4 6.4,12.8 7.4,12.8C6.8,14.4 6,15.6 4.4,15.6ZM13.2,16.6C13.6,14.8 14.6,14.2 15.4,14.2C15,15.6 14.4,16.6 13.2,16.6ZM23.2,15.6C23.6,13.8 24.8,13.2 25.8,13.2C25.2,14.6 24.6,15.6 23.2,15.6Z", "#d0f030") + rect(17.8, 14.6, 4, 2.6, "#fff", .4, f'stroke="{BARK}" stroke-width=".8"') + rect(17.6, 17.2, 4.4, 1.4, "#e07c18"))
    d["lm_rock"] = (inked("M11,2.4C13,1 19,1 21,2.4L23,6L27.6,9.6L29.6,15C30,19 27,21.6 23,21.6H8C5,21.4 3.2,19 3.4,15.6L5.4,10L9.4,7Z", "#f0dcac", BARK, 1.4) + path("M8.6,7.8C14,10 20,9.6 25.6,8.4L27.4,10C21,12 12,12.4 7,9.8ZM4.6,14.4C10,17 20,17 28.8,13.4L29.2,15.6C22,19 10,19 4.4,16.4Z", "#cc6c50") + path("M4,18C10,21 22,21 29,17.6C28.4,20.2 26,21.4 23,21.4H8C6,21.4 4.6,20 4,18Z", "#d8a468") + door(16, 7.4, 2.4, 2.8, INK) + door(22.4, 13, 2.6, 3, INK) + door(12.6, 18.6, 3, 3.4, INK))
    d["lm_fort"] = (line("M13.4,6.4C13,4 17,4.6 16.4,2.6M15.4,7C16,5 20,6.4 21,4", "#6c7878", 1.8) + path("M1.4,18.6C6,21.6 18,21.6 22.6,18.4L20,23H5Z", "#e4ece8") + inked("M2.4,19C2.4,15 6,13.6 7,10.4L9.4,7.4H15.4L17.6,10.4C18.4,13.6 21.8,15 21.6,19C18,21 6,21 2.4,19Z", "#68706c", INK, 1.4) + path("M4,17.6C4.6,14.6 7.4,13 8.4,10.6L10,8.6H12C10.8,12 8.6,15 7.6,18.6Z", "#b0b8b4") + door(12, 20.4, 7, 7.4, INK, "#8c9490"))
    blade = "M12,12C10,9 10,5.4 13,2.4C13.8,4.4 16,5.4 17.6,5C15.4,7 14.4,9 14.6,11Z"
    d["lm_wheel"] = "".join(f'<g transform="rotate({a} 12 12)">{path(blade, green[0], f"stroke={chr(34)}{green[1]}{chr(34)} stroke-width={chr(34)}1.6{chr(34)} {r}")}</g>' for a in range(0, 360, 60)) + "".join(f'<g transform="rotate({a} 12 12)">{path("M12,12C11,9.4 11.4,7 13,5C13.2,7 13.4,9 13.4,11.6Z", BARK)}</g>' for a in range(0, 360, 60)) + circle(12, 12, 2.6, BARK)
    d["lm_owl"] = inked("M4.6,4.6L6.4,6H9.8L11.6,4.6V10.4C11.6,12.6 4.6,12.6 4.6,10.4Z", "#c8880c", BARK, 1.1) + circle(6.7, 7.8, .9, "#fff0a0") + circle(9.5, 7.8, .9, "#fff0a0") + circle(6.7, 7.9, .4, INK) + circle(9.5, 7.9, .4, INK) + rect(5, 10.4, 6.2, 2.6, "#fff", .5, f'stroke="{BARK}" stroke-width=".9"') + rect(7, 10.4, 2.2, 2.6, BARK)
    d["lm_cottage"] = inked("M4.2,8.4H10.6V12H4.2Z", "#f8f0b8", BARK, 1) + inked("M8,1.8L10.4,.8V3.8L11.8,8.6H3L4.2,5Z", green[0], BARK, 1.2) + path("M7.6,2.8L4.8,5.6L4.2,7.8H6.4Z", green[2]) + door(7.4, 12, 2.4, 2.8)
    d["lm_stand"] = rect(4, 0, 8, 3.6, "#b8a8a8", .6, 'stroke="#6c5454" stroke-width=".8"') + rect(4.4, 2.2, 7.2, 1.2, "#f0ecec") + rect(5, 3.8, 6, 3.2, "#f87808", .4, 'stroke="#6c5454" stroke-width=".7"') + rect(5.8, 4.8, 1.8, 2.2, BARK) + rect(8.6, 4.8, 1.7, 1.2, "#e8e0d0")
    d["lm_igloo"] = inked("M1,11.8C1,9 4,8.4 5.6,7.4L6.4,4L8,2.2H11.6L12.6,6.4L14.8,9.4C15.6,12 14,14 11,14.4H3.4C2,14 1,13 1,11.8Z", "#fff", BARK, 1.2) + path("M6.8,5L9,6L12,5L12.6,9.4L7,8.8Z", "#a0dcfc") + path("M2,12.2C6,13.4 11,12.8 15,11C14.6,13 13,14.2 11,14.4H3.4C2.6,14 2.2,13.4 2,12.2Z", "#8878d8")
    d["lm_lodge"] = inked("M1,11V6.4L4,4L7,3.6L8,1.4H12.2L13.4,3.6L15.4,6V10.8L14,14.6H11L10.4,11.8H3L2.6,13.4H1.2Z", "#6c4434", BARK, 1.2) + path("M1.8,6.8L4.2,4.8H7.6L8.4,2.2H10L8.4,8H1.8Z", "#a88868") + path("M1.6,10H14.6V11.6H1.6Z", "#a88868") + rect(3, 8, 3.8, 2.2, "#e8b010", .4) + rect(4.4, 8, 1.4, 2.2, BARK)
    hill = lambda a, b, c, e: inked("M2,8C2.4,6 4,5.6 5,5L6,1.8H8.4L11,5C12.6,5.6 13.2,6.8 13,9.6C12.4,12.2 2.8,12.2 2,9.6Z", a, BARK, 1.2) + path("M6.6,2.6H7.8V6H5.6Z", b) + path("M2.4,6.6C5,8 10,8 12.8,6.4V8.4C10,10 5,10 2.2,8.4Z", c) + path("M2.8,10C6,11.4 9.6,11.4 12.4,9.8", "none", f'stroke="{e}" stroke-width="1"')
    d["lm_hill"], d["lm_dune"], d["lm_mesa"] = hill("#786014", "#b0a874", "#b0e808", "#708c04"), hill("#a07820", "#dcc084", "#e8bc30", "#886008") + door(5.6, 8.6, 2, 2, BARK), hill("#a04c30", "#f4e0b0", "#f0dcac", "#a04c30") + door(6, 8.6, 2, 2, INK)
    d["lm_barrel"] = path("M1,18.6C4,21.8 13,21.8 16,17.6L14,22.6H3Z", "#e4f4c8") + line("M9,6V1", "#4c5858", 1.2) + path("M9.4,1.2H13L12,2.8L13,4.4H9.4Z", "#dce4e0", 'stroke="#98a4a0" stroke-width=".5"') + inked("M4,12H12.6V19C12.6,21 4,21 4,19Z", "#88781c", BARK, 1.2) + path("M4.6,13H7.4V20C5.6,19.8 4.6,19.4 4.6,18.8Z", "#b4a870") + inked("M3,6.6L5.6,7.2H11L15.2,6V9L12.8,10.4V12.2C11,13.6 5.6,13.6 4,12.2V9Z", "#58645f", INK, 1.2) + path("M5,8.4H8V12.4C6.4,12.4 5.4,12 5,11.6Z", "#a4b0ac") + path("M4.2,12.8C7,14.4 10,14.4 12.4,12.8V14.4C10,15.8 7,15.8 4.2,14.4Z", "#a8e010")
    d["lm_hare"] = inked("M4,5.4C1.6,3.6 1.2,1.6 1.6,.8C3.4,1 4.6,2.6 5,4.6ZM12,5.4C14.4,3.6 14.8,1.6 14.4,.8C12.6,1 11.4,2.6 11,4.6Z", "#f8d8a0", INK, 1.2) + inked("M8,4C12,4 14,5.6 14,8.4C13.8,10.6 11,11.2 8,11.2S2.2,10.6 2,8.4C2,5.6 4,4 8,4Z", "#e4d4a0", INK, 1.3) + path("M8,4.6C6.4,5 6,7 6,8.4H10C10,7 9.6,5 8,4.6Z", "#fff8dc") + circle(4.7, 7.6, 1.2, "#fff") + circle(11.3, 7.6, 1.2, "#fff") + circle(4.9, 7.7, .7, INK) + circle(11.1, 7.7, .7, INK) + path("M7,8.4H9L8,9.4Z", "#f86c10") + circle(3.4, 9.4, .9, "#ff9048") + circle(12.6, 9.4, .9, "#ff9048") + rect(7.2, 9.6, 1.6, 1.4, "#fff", .3) + line("M3.6,12V14.4M12.4,12V14.4", INK, 2)
    d["lm_cave"] = inked("M1.4,10.8C1.4,5 4,1.6 7.6,1.6S14.4,5 14.6,10.8Z", "#5c3828", BARK, 1.3) + path("M2.2,10.2C2.4,5.8 4.4,2.4 7.8,2.4C10,3 11.4,4.8 11.8,6.6C8,6 5.6,8 5.4,10.2Z", "#a88868") + door(8.2, 10.8, 3.8, 3.8)
    d["lm_flower"] = "".join(f'<g transform="rotate({a} 8 8.4)">{ellipse(8, 4.8, 1.5, 2.6, "#d04808", "stroke=" + chr(34) + "#ffc008" + chr(34) + " stroke-width=" + chr(34) + "1.6" + chr(34))}</g>' for a in range(0, 360, 60)) + "".join(f'<g transform="rotate({a} 8 8.4)">{ellipse(8, 5.4, 1.2, 2, "#b03408")}</g>' for a in range(0, 360, 60)) + circle(8, 8.4, 2, "#681004")
    return d


def st():
    d = places()
    violet = "#7850ff"
    side = (inked("M4.4,.4H8.8V5H5.2V3Z", "#1c1c28", INK, .8) + path("M5.8,1H6.8V4.6H5.8Z", "#74644c") + inked("M12,3.6H15.6V5.4H12Z", "#74644c", INK, .7) + inked("M2.8,5H15V15H2.8Z", violet, "#3408b0", 1.1) + rect(3.4, 5.6, 11.2, 4.2, "#20202c", .3) + "".join(rect(x, 5.8, 1.1, 4.2, "#fff") for x in (3, 5.7, 8.4, 11.1, 13.6))
            + rect(2, 10, 13.2, 1.1, "#ffdc08", .3) + path("M13,4.6H15.4V6H13Z", "#c0a8ff") + inked("M.8,9.6L2.6,8.8V13H1Z", "#a08c6c", INK, .7) + circle(5.6, 15, 1, INK) + circle(12, 15, 1, INK))
    d["car"], d["car_up"] = side, f'<g transform="translate(16 0) rotate(90)">{side}</g>'
    d["bones"] = circle(7.6, 7.6, 5.6, "#fff") + ellipse(7.6, 7, 4.2, 3.6, "#e8e0c8", f'stroke="{BARK}" stroke-width="1"') + rect(5.4, 9.4, 4.4, 2.6, "#e8e0c8", .6, f'stroke="{BARK}" stroke-width=".9"') + circle(5.9, 7.2, 1.1, BARK) + circle(9.3, 7.2, 1.1, BARK) + line("M6.8,10V11.6M8.4,10V11.6", BARK, .6)
    medal = lambda a, b, c: (path("M8,1.2C10,-.4 14.8,0 14.6,4.4C14.4,7.6 11.6,8.6 10.8,10V13.4H5.2V10C4.4,8.6 1.6,7.6 1.4,4.4C1.2,0 6,-.4 8,1.2Z", "#fff", f'stroke="#fff" stroke-width="1.8" {r}') + rect(5, 14, 6, 2, BARK) + inked("M8,2.4C9.6,.6 13.4,1.2 13.2,4.6C13,7.2 10.4,8 9.4,9.6V12.4H6.6V9.6C5.6,8 3,7.2 2.8,4.6C2.6,1.2 6.4,.6 8,2.4Z", b, a, 1.2) + circle(8, 5.2, 2.4, c) + circle(7.4, 4.6, 1, "#fff"))
    d["medal_a"], d["medal_b"], d["medal_c"] = medal("#5c3408", "#c88808", "#ffe820"), medal("#403c38", "#a8a8a0", "#f85010"), medal("#282048", "#8878b0", "#7850ff")
    up = "M8,1.4L13.4,7.4H10.2V15H5.8V7.4H2.6Z"
    turn = "M9.4,1.4L14.6,6.6L9.4,11.8V8.6H7.4V14.6H3.2V4.8H9.4Z"

    def arrow(shape, how, w=16):
        g = "ar" + "".join(c for c in how if c.isalnum())
        s = path(shape, "#fff", f'stroke="#fff" stroke-width="2.6" {r}') + path(shape, f"url(#{g})")
        return f'<linearGradient id="{g}" x1="0" y1="0" x2="0" y2="1"><stop offset=".2" stop-color="#10e8ff"/><stop offset=".6" stop-color="#1090f0"/><stop offset="1" stop-color="#0848a0"/></linearGradient><g transform="{how}">{s}</g>'
    for i, a in enumerate((0, 180, 90, 270)):
        d[f"ahead_{i}"] = arrow(up, f"rotate({a} 8 8)")
    flip_x, flip_y, left = "translate(16 0) scale(-1 1)", "translate(0 16) scale(1 -1)", "rotate(-90 8 8)"
    for i, how in enumerate(("", flip_y, flip_x, f"{flip_x} {flip_y}", f"{flip_y} {left}", left, f"{flip_x} {flip_y} {left}", f"{flip_x} {left}")):
        d[f"turn_{i}"] = arrow(turn, how)
    for n in ("ahead_0", "ahead_2", "turn_0", "turn_2", "turn_4", "turn_5"):  # the shadow below, a piece of its own
        d[n + ".1"] = re.sub(r"url\(#\w+\)|#fff", "#301800", d[n])
    d["elder"] = (inked("M3.4,6.4C3,3 5,1 7.6,1S12.4,3 12,6.4Z", "#dce4e0", INK, 1.2) + inked("M2,7.6L13.6,7.6C14,11 11.4,14 7.8,15C4,14 1.6,11 2,7.6Z", "#ccb880", INK, 1.2) + inked("M4,11.4C5.4,10.8 6.8,11 7.8,11.6C8.8,11 10.2,10.8 11.6,11.4C11,13.6 9.4,14.6 7.8,15.2C6.2,14.6 4.6,13.6 4,11.4Z", "#eef2f0", INK, .7)
                  + "".join(circle(x, 9.4, 1.1, "#fff") + circle(x + e, 9.5, .6, INK) for x, e in ((5.4, .2), (10.2, -.2))) + line("M3.8,7.8L6.6,8.2M11.8,7.8L9,8.2", "#806c40", .9) + line("M7.8,8.6V11", "#907c50", 1.4))
    from maps import stairs
    c = ("#702c00", "#4c4c58", "#646470", "#848894")
    d["stairs_a"], d["stairs_b"], d["stairs_c"], d["stairs_d"] = stairs(c, True, False), stairs(c, True, True), stairs(c, False, True), stairs(c, False, False)
    return d


def ph():
    from maps import stairs
    d = {}
    c = ("#7c4428", "#746c60", "#8c988c", "#a4b4b0")
    d["stairs_a"], d["stairs_b"], d["stairs_c"], d["stairs_d"] = stairs(c, True, False), stairs(c, True, True), stairs(c, False, True), stairs(c, False, False)
    for i, (hood, dark) in enumerate((("#f80c08", "#a00808"), ("#6008f8", "#3808a0"), ("#f8a010", "#a86008"), ("#28b060", "#106c38"))):
        d[f"hood_{i}"] = inked("M8,2.2C12.6,3 14,6.4 13.6,13.4H2.4C2,6.4 3.4,3 8,2.2Z", hood, INK, 1.4) + path("M12.8,12.8C13.2,7.4 12,4.4 9.2,3.4C10.8,6 11.6,9 11.6,12.8Z", dark) + path("M3.9,9.4C3.9,6.6 5.6,5.4 8,5.4S12.1,6.6 12.1,9.4S10.6,13.2 8,13.2S3.9,12.2 3.9,9.4Z", "#fcd8a0", f'stroke="{INK}" stroke-width=".8"') + ellipse(6.2, 9, .8, 1.1, "#204830") + ellipse(9.8, 9, .8, 1.1, "#204830") + circle(4.9, 11, .7, "#f88878") + circle(11.1, 11, .7, "#f88878") + line("M7.4,11.6H8.6", "#a85838", .6)
    crystal_ = lambda s, l: inked(s, "#e498f0", INK, 1.5) + path(l, "#fff") 
    d["gem_tri"] = crystal_("M8,2.4L14,10L12.4,13H3.6L2,10Z", "M8,3.6L10.8,9.6H5.2Z") + path("M3,10.4H13L12,12.4H4Z", "#c868e0")
    d["gem_square"] = crystal_("M4,3.2H12L14,6.8L12.4,13H3.6L2,6.8Z", "M8,5.2L10.8,9.6H5.2Z") + path("M3,10.4H13L12.2,12.4H3.8Z", "#c868e0")
    d["gem_round"] = crystal_("M5,2.8H11L14.4,6.4L10.6,12.8H5.4L1.6,6.4Z", "M6,4.8H10L11.4,7L9.4,9.6H6.6L4.6,7Z") + path("M5,10.6H11L10.2,12.2H5.8Z", "#c868e0")
    lady = lambda: (inked("M8,3.4C11.6,3.4 13.2,5.4 13.2,8.4C13.2,11.6 11,13.8 8,13.8S2.8,11.6 2.8,8.4C2.8,5.4 4.4,3.4 8,3.4Z", "#3c1c0c", INK, 1.2) + path("M8,5.4C10.8,5.4 12,7 12,9C12,11.6 10.2,13.2 8,13.2S4,11.6 4,9C4,7 5.2,5.4 8,5.4Z", "#e89040") + path("M4,8.4C4.4,5.6 6,4.8 8,4.8S11.6,5.6 12,8.4C10.4,7.2 9,6.4 8,6.4S5.6,7.2 4,8.4Z", "#5c3010")
                    + rect(6.8, .8, 2.4, 2.8, "#ff1888", 1, f'stroke="{INK}" stroke-width=".9"') + ellipse(6, 9.2, 1.1, .8, "#fff") + ellipse(10, 9.2, 1.1, .8, "#fff") + circle(6.2, 9.3, .6, "#28a010") + circle(9.8, 9.3, .6, "#28a010") + path("M6.8,11.4H9.2L8,12.4Z", "#ff3878"))
    from maps import pin
    d["lady"], d["lady_pin"] = lady(), pin(group(lady(), 2.6, .1, .68), dark=None)
    frog = lambda rim: inked("M8,1.8C10.8,2.6 13.6,4.6 13.8,8V13.8H2.2V8C2.4,4.6 5.2,2.6 8,1.8Z", "#f8a810", rim, 3.4) + inked("M8,1.8C10.8,2.6 13.6,4.6 13.8,8V13.8H2.2V8C2.4,4.6 5.2,2.6 8,1.8Z", "#f8a810", INK, 1.3) + path("M8,2.6C7,4 6.8,6 7,7.4H9C9.2,6 9,4 8,2.6Z", "#ffd850") + path("M3,8.4L7,9.4L8,12L9,9.4L13,8.4V13.2H3Z", "#d07c30") + ellipse(5.6, 9.8, 1.4, 1.2, "#fff") + ellipse(10.4, 9.8, 1.4, 1.2, "#fff") + circle(6, 10, .7, INK) + circle(10, 10, .7, INK) + line("M3.4,7.4L7,9M12.6,7.4L9,9", "#603008", 1) + path("M7.2,10.8H8.8V13.4H7.2Z", "#803808")
    d["knight"], d["knight_on"] = frog("#fff"), frog("#fff010")
    d["pebble"] = inked("M3,4H11L13.4,6.4V10L11,12.6H4L1.8,10V6.4Z", "#5c9048", "#407838", 1) + path("M3.8,4.8H10L11,6H4Z", "#90c078")
    d["fish"] = path("M.6,8.2H6C7.4,6.2 9.6,5.4 11,5L10.4,3H13L14.4,5C16.4,5.4 18,6.4 19,7.4L22.6,5.4L21.8,8L22.8,10.8L19,9.4C17.4,11 15.4,11.6 13,11.8L12.6,13H10.6V11.6C8.6,11 7,10 6,8.8H.6Z", "#1064a4", 'stroke="#1064a4" stroke-width=".6" stroke-linejoin="round"')
    whirl = lambda n: "".join(circle(n / 2 - n * o, n / 2, n * a, c) for o, a, c in ((0, .48, "#b0e488"), (.0, .36, "#085818"), (.05, .28, "#b0e488"), (.07, .24, "#085818"), (.12, .17, "#b0e488"), (.16, .125, "#085818")))
    d["whirl"], d["whirl_small"] = whirl(32), whirl(16)
    d["leaf_gem"] = inked("M8,2L13,7.8L8,13.6L3,7.8Z", "#58c0a8", "#38988c", 1) + path("M8,2.8L8.6,7.4L3.8,7.8Z", "#e8f4a0") + path("M8.6,7.4L12.2,7.8L8,12.8Z", "#38988c")
    return d
