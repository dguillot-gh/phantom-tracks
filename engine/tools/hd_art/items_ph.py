"""The items of Phantom Hourglass on the button and in the item row (16x16). Each keeps the shapes, places and colours of the
game's own picture, with clean edges, a light, a middle and a dark tone and the light from the top left."""
from drawings import circle, line, path
from treasures import body, curve, oval, soft

INK = "#100808"
GOLD, GLOW, RUST, WINE = "#b88c00", "#ffec1c", "#944210", "#7b1010"
STEEL, PALE, IRON = "#8c9c9c", "#cdcdcd", "#6a6a6a"


def shovel():
    grip = "M10.5,.5H11.9L15.4,3.9V5.3H10.5Z"
    blade = (soft("1.6,5 6,3.6 6.2,8 3.8,10 3.6,15 -.5,15 -.5,8", STEEL) + soft("4.2,14.6 3,12.6 4.4,10.4 6.6,9.4 9,10.2 12,8.8 12.4,12 9,15.6", PALE) + line("M1.3,7.6C.9,9.4 .9,11.4 1.4,13", "#b4c4c4", .8)
             + line("M5.2,9.9C3.4,10 2.3,10.6 2.5,11.7C2.7,12.5 3.6,12.7 4.6,12.5", IRON, .75) + line("M2.4,14.5H8.2C9.8,13.6 11,12 11.2,9.8", IRON, .9) + line("M6.4,11.4H9.4", "#f4f4f4", .7))
    return (line("M8.4,8.2L11.2,4.8", INK, 3.4) + path(grip, INK, f'stroke="{INK}" stroke-width="1.3" stroke-linejoin="round"') + line("M8.4,8.2L11.4,4.6", RUST, 2.1) + line("M8.1,7.6L10.8,4.4", "#c8981c", .8)
            + line("M10.8,.9V4.6H14.6", IRON, 1.2) + line("M11,.9L15,4.6", RUST, 1.6) + line("M12,.8L15.1,3.7", "#c8981c", .95)
            + body("!5.9,4.3 4.2,4.3 2.2,5.4 .7,8 .5,11 .7,13.6 2.6,15.3 5.4,15.5 8.2,15.3 10,13.7 11.5,11.9 !11.7,9.5 9,9.9 7,8.8 6,7", STEEL, INK, blade, "b", .95)
            + circle(7.1, 7.9, 2, "#0c2c6c") + circle(7, 7.8, 1.5, "#0a50c0") + circle(6.7, 7.5, .95, "#1470ff") + circle(6.4, 7.2, .5, "#9cceff"))


def bow():
    limb = (body("5.2,2.6 6,1.3 8,1.1 11,1.2 !13,1.1 !13.5,.4 !14.9,.4 15.5,1.8 15.5,3.6 !15,4.6 11,4.5 7.4,4.5 5.6,4", GOLD, INK,
                 soft("8,1.9 12,1.9 12.1,2.9 8,2.9", GLOW) + line("M8,4H12.6", "#8a6400", .7) + path("M4,0H7.6C8.3,1.6 8.3,3.4 7.6,5H4Z", STEEL) + path("M16,0H13C12.3,1.6 12.3,3.4 12.8,5H16Z", STEEL)
                 + path("M4,3.4C5.6,3 7,3.2 8,3.5L7.6,5H4ZM12.5,3.3C13.6,3.4 14.4,2.4 14.4,.6L16,.4V5H12.8Z", IRON) + line("M6.2,2H7.2M13.7,1.3V2.2", PALE, .6), "l", .9))
    other = limb.replace('"l"', '"k"').replace("#l)", "#k)")
    fletch = (line("M9.2,9.2L12.9,12.9", GOLD, 1) + path("M9.3,9.9L12.4,13L11.9,14.1L11.1,14.1L9.3,12Z", "#f23a3a") + path("M9.9,9.3L13,12.4L14.1,11.9V11.1L12,9.3Z", "#8c1414") + line("M9.9,10.9L11.6,12.9", "#ff8c84", .45))
    return (line("M12.2,4.4L4.4,12.2", INK, 1.7) + line("M12.2,4.4L4.4,12.2", "#a4b4b4", .75) + limb + f'<g transform="matrix(0 1 1 0 0 0)">{other}</g>'
            + line("M3,3L10,10", INK, 2.3) + line("M4.7,4.7L5.5,5.5", INK, 3.3) + line("M2.8,2.8L10,10", "#c8981c", 1.15) + line("M4.7,4.7L5.5,5.5", GOLD, 2.1) + line("M4.9,4.3L5.9,5.3", "#e8c040", .6)
            + path("M9.3,9.3H12L14.1,11.1V11.9L11.9,14.1H11.1L9.3,12Z", INK, f'stroke="{INK}" stroke-width="1.3" stroke-linejoin="round"') + fletch
            + path("M.5,.5H3.9L3.4,2.4L2.4,3.4L.5,3.9Z", PALE, f'stroke="{INK}" stroke-width=".9" stroke-linejoin="round"') + path("M.9,.9L2.9,2.9L.9,3.4Z", STEEL) + line("M1.1,.95H3.1", "#fff", .5))


def bomb():
    ball = (soft("9.6,3 15.4,3 15.4,16 6,16.4 4,14.6 7.4,14.2 9.8,12 10.4,9", "#003c8c") + line("M4,13.4C5.6,14.9 9,15 11,13.9", "#0a50b4", .7)
            + oval(4.9, 8.1, 1.25, .95, "#8cc4ff", -45) + oval(4.9, 8, .85, .6, "#fff", -45))
    cap = (path("M3,0H6.6V8H3Z", STEEL) + path("M8.2,0H15V8H7.4C8.2,5.6 8.3,3.4 8.2,0Z", IRON) + line("M5.6,3V5.8", PALE, 1) + line("M5,2.5C6.8,3.3 10,3.3 12,2.5", "#505050", .5) + line("M9.6,1.7H11", "#a4b0b0", .8))
    return (circle(8.45, 10, 5.95, INK) + body("8,4.2 11.2,5 13.3,7.2 13.9,10 13.2,12.8 11,14.8 8,15.3 5,14.7 3,12.6 2.4,10 3,7 5,5", "#0a6cf8", "#0c2c6c", ball, "b", .85)
            + body("4.4,2.8 5.6,1.5 8.4,1.2 11,1.5 12.4,2.8 12.6,5.2 10.8,6.1 8,6.3 5.4,6.1 4.3,5.2", STEEL, INK, cap, "c", .8)
            + path("M7.1,2.9V.5H9.2V2.9Z", GOLD, f'stroke="{INK}" stroke-width=".8" stroke-linejoin="round"') + line("M7.75,1V2.6", GLOW, .7))


def boomerang():
    arm = (path("M-1,-1H5V1.8H-1Z", STEEL) + path("M2.2,-1H5V1.8H2.2Z", IRON) + line("M1.4,2.7V5.4", GLOW, 1.1) + line("M2.9,1.4V7", "#8a6400", .7)
           + line("M7,12.5H11.9", GLOW, 1.1) + line("M6,13.9H13", "#8a6400", .6) + path("M13,10H17V16H13Z", STEEL) + path("M14.2,10H17V16H13.6Z", IRON) + line("M1.1,12.6V13.3", GLOW, .9))
    plate = soft("!1.9,7 !3.4,5.6 !4,8 !5.4,9.3 !7.6,9.3 !7,11.3 !5,13.9 !2.1,13.6 !1.9,11.9 !.4,11.5 !.4,8", STEEL, f'stroke="{IRON}" stroke-width=".5" stroke-linejoin="round"')
    return (path("M1,0H4.1V7.2L5.5,9H7.9L8.7,10.3H14.2L16,12.3V15H0V12Z", INK)
            + body("!.3,.4 !3.1,.4 3.3,6.6 4.4,9.2 6.8,10.6 !13.6,11 !15.2,12.3 !15.2,14.2 !.3,14.2", GOLD, INK, arm, "b", .75) + plate
            + path("M6.9,9.5L6.6,11.2L4.9,13.6H6L7.6,11.6V9.5Z", IRON) + line("M1.1,8.3L2.6,7", "#c4d0d0", .7) + line("M4.3,8.3L5.2,9.5", GOLD, 1)
            + circle(3, 10, 1.4, WINE) + circle(2.9, 9.9, 1.05, "#d80808") + circle(2.6, 9.6, .5, "#ff6c60"))


def chu():
    ink, deep, mid, hi, gold, olive = "#04123c", "#002c74", "#0442b0", "#0c60ff", "#ffe010", "#a89c2c"
    side = (soft("!10,0 !15,0 !15,7 13,8.4 11.8,11.4 8,15 15,15 14.2,7.6 13,5.4 12.6,2", deep) + soft("3.4,.6 4.2,2 3.4,4.6 3,8 3.6,11.6 1.6,10.6 .2,8 .8,4.6 2,2", hi) + line("M4.4,1.2C4.9,3 3.9,4.6 4,7", deep, .9) + line("M5,4.5C8,3.9 10.4,3.7 12.6,2.2", "#2c68d8", .7)
            + soft("4.9,2.2 7.9,2.2 7.7,3.2 5.9,3.7 4.9,3.5", gold) + line("M5.3,3.5L7.4,3.2", olive, .5)
            + soft("15.2,6 13.2,7 12.4,9.6 10.8,11.4 8.6,13.6 12,14 15,11.6", olive) + soft("14.7,6.6 13.5,7.4 13.1,9 14.6,9.6", gold) + soft("-.4,9.8 1.8,10.1 3,11.1 2.8,12.9 .6,12.8", olive) + line("M1.9,10.8L2.6,11.5", gold, .7)
            + soft("1,6.5 1.9,7 1.9,8.6 1.1,8.9 .7,7.8", gold) + soft("4,8.9 5,7.5 6.9,7.2 6.9,8.9 5.7,10 4.2,9.9", gold, 'stroke="#5c9480" stroke-width=".55"') + line("M5.2,8.3L6.3,7.9", "#fff8a0", .5))
    return body("!3.4,.5 !4.6,.5 !4.9,2 7,1.9 !9.6,2.2 !10.6,1.5 !13.5,1.5 !13.7,5.6 14.5,7 14.5,10.2 13,12.4 10.8,13.4 7,13.5 3.2,13.4 1.2,12.3 .5,10 .5,6.6 1.2,4.2 1.7,2.2", mid, ink, side, "b", .95)


def hook():
    rope = "M6.4,3.4C7.2,1.5 9,.95 10.6,1.3C13.6,2 14.9,5 14.3,8.4C14,10 13.4,11.2 12.6,12.1"
    tail = "M1,2.4C2.8,1.5 4.6,2.1 6,3.7"
    claw = lambda points, fill, inside, name: body(points, fill, INK, inside, name, .85)
    left = claw("7.4,5 4.6,4.7 2.4,4.9 .7,5.6 .5,8 .5,11.3 1.7,11.4 2,9 2.3,7.5 4.4,7.3 7,7.6", STEEL, line("M1,6C3,5.2 5,5.2 7,5.5", PALE, .8) + line("M1.5,11.4C1.4,9.2 1.7,7.3 2.5,6.9C4,6.6 5.6,6.8 7,7.2", IRON, .7), "l")
    right = claw("8.4,5.4 10.6,5.8 12.1,7.2 12.1,9.4 11,11.2 10.6,14 9.6,15.4 7,15.5 !4.5,15.3 !4.7,14.1 7,13.9 8.4,13 8.8,11 9.9,9.2 9.6,8.3 8,8", STEEL,
                 line("M8.6,6.3C10.6,6.6 11.3,7.4 11,9C9.8,10.8 9.9,12.6 9,13.9", "#a8b8b8", .8) + line("M12,7C12,10 10.8,11 10.4,14C9.6,15.2 7,15.2 4.6,14.9", IRON, .9) + line("M10,9.9L9.7,11", PALE, .7), "r")
    front = claw("6.6,4 7.5,3.4 8.9,4.4 9.1,6.6 7.9,8.9 6.3,10.7 4.6,11.6 3.6,13.3 !2.4,13.3 2.3,11.6 3.9,9.9 5.4,8.2 6.4,6.4", PALE,
                 line("M9,5C8.9,7.6 7,10.4 4.8,11.4", STEEL, .9) + line("M4.9,10.1L2.6,13.4", IRON, 1.7) + line("M7.2,4.8C7.1,6.6 5.8,8.4 4.7,9.6", "#fff", .7), "f")
    return (line(rope, INK, 3.3) + line(rope, GOLD, 2.2) + line(rope, "#e0b428", .6, 'transform="translate(.35 -.45)"') + line("M8.1,2.2L9.6,1M10.3,2.5L11.9,1.6M12,4.1L13.8,3.4M12.9,6.4L14.8,6.4M12.9,8.7L14.6,9.3M12.3,10.6L13.9,11.1", RUST, .85)
            + line("M8.6,4.3C10.4,2.9 11.9,4 11.8,6.2", INK, 2.3) + line("M8.6,4.3C10.4,2.9 11.9,4 11.8,6.2", GOLD, 1.25) + line("M10.4,3.9L11.3,4.5", RUST, .7)
            + line(tail, INK, 2.9) + line(tail, GOLD, 1.8) + line("M1.1,2.9C2.7,2 4.2,2.6 5.6,4", RUST, .7) + line("M1.7,1.8C2.9,1.5 4,1.8 4.9,2.5", "#e0b428", .5) + left + right + front)


def hammer():
    block = (wedge("3.6,12.2 11.4,4.2 16,8 8,16", WINE) + line("M2.3,9.9L9.3,2.8", "#b05c20", 1) + line("M4.5,12L11.6,4.9", "#a02c18", .5))
    band = lambda a, b: line(f"M{a}L{b}", "#8a6400", 1.9) + line(f"M{a}L{b}", GOLD, 1.5)
    return (line("M10.4,10.4L14.4,14.4", INK, 3.3) + line("M11.4,11.4L14.4,14.4", "#003c8c", 2.3) + line("M11.5,11.1L14.5,14.1", "#1470ff", 1.3) + line("M11.9,11.1L13.6,12.8", "#6cacff", .5)
            + line("M9.9,10.9L11.1,9.7", INK, 2.6) + line("M10,10.9L11.2,9.7", IRON, 1.6) + line("M10.1,10.4L10.7,9.8", PALE, .9)
            + line("M2.9,3.1L4,4.2", INK, 2.3) + line("M3.3,2.9L4.2,3.8", STEEL, 1.1)
            + body("7.1,.5 8.6,.6 11.2,3.1 13.1,5.3 13.2,6.9 10,10.1 6.9,13.3 5.4,13.2 2.7,10.7 .6,8.6 .5,7.1 3.8,3.7", RUST, INK, block + band("7,.4", "13.7,7.1") + band("0,7", "6.9,13.9") + line("M8.3,1L12.4,5.2M1.1,7.5L5.3,11.8", "#e0b428", .6), "b", .95))


def wedge(points, fill):
    return path("M" + "L".join(points.split()) + "Z", fill)


def potion(dark, mid, light):
    loop = "M4.9,5.2C2.6,4.6 1,6 1.6,7.9C1.8,8.8 2.4,9.4 3.1,9.5"
    flask = "M5.5,4.9H10.5V7.4C12.4,8.4 13.9,9.8 13.9,11.6C13.9,14 11.6,15.1 8,15.1S2.1,14 2.1,11.6C2.1,9.8 3.6,8.4 5.5,7.4Z"
    sides = lambda c, w: line(loop, c, w) + line(loop, c, w, 'transform="matrix(-1 0 0 1 16 0)"')
    return (sides(INK, 3.1) + path("M2,5.4H14L13,9.4H3Z", INK) + path(flask, INK, f'stroke="{INK}" stroke-width="1.7" stroke-linejoin="round"') + path("M5.3,2H10.7V5.4H5.3Z", INK, f'stroke="{INK}" stroke-width="1.7" stroke-linejoin="round"')
            + sides("#fff", 1.25) + line("M13,9.3C14,8.9 14.5,8 14.5,7", "#c4c4c4", .8) + path(flask, "#fff") + path("M10,5V7.6C12,8.6 13.4,9.8 13.4,11.6C13.4,13.6 11.4,14.6 8.6,14.7L8.6,15.1C11.6,15.1 13.9,14 13.9,11.6C13.9,9.8 12.4,8.4 10.5,7.4V5Z", "#c4c4c4")
            + path("M6.3,5.2H9.7V7.8C11.6,8.8 13,10 13,11.6C13,13.4 11,14.1 8,14.1S3,13.4 3,11.6C3,10 4.4,8.8 6.3,7.8Z", dark) + path("M6.3,5.2H8.9C8.9,7.4 9.4,8.4 10.2,9.6C10.6,11.4 8,12.2 3.6,12.4C3.2,12.2 3,12 3,11.6C3,10 4.4,8.8 6.3,7.8Z", mid)
            + line("M6.9,6V8.1C6,8.7 5,9.3 4.4,10.2", light, .7) + oval(5.5, 9.5, .75, .55, "#fff", -40)
            + path("M5.2,2.1H10.8L10.4,4.9H5.6Z", "#c4c4c4") + path("M5.2,2.1H9.4L9,4.9H5.6Z", "#fff") + oval(8, 3.3, 2.1, .5, INK))


def ph():
    return {"it_shovel": shovel(), "it_bow": bow(), "it_bomb": bomb(), "it_boomerang": boomerang(), "it_chu": chu(), "it_hook": hook(), "it_hammer": hammer(),
            "it_potion_r": potion("#840000", "#c84c48", "#f0908c"), "it_potion_p": potion("#420084", "#8c4cc8", "#c094f0"), "bag": potion("#848400", "#e0e000", "#fcfc90")}
