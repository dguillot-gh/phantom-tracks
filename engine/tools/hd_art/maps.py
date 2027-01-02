"""The maps' icons, tools and floor signs, the buttons and frames of the Collection screens, and the larger items."""
from drawings import circle, digit, line, path, rect, text
from icons import inked

INK = "#0c0a10"


def group(s, x=0, y=0, k=1, extra=""):
    return f'<g transform="translate({x} {y}) scale({k}) {extra}">{s}</g>'


def ellipse(x, y, rx, ry, fill, extra=""):
    return f'<ellipse cx="{x}" cy="{y}" rx="{rx}" ry="{ry}" fill="{fill}" {extra}/>'


# ---- faces, 16 x 16 ----------------------------------------------------------------------------------------------------
def eyes(x0, x1, y, w=1.15, h=1.75, white=True):
    s = ""
    for x, out in ((x0, -1), (x1, 1)):
        s += (ellipse(x + out * .55, y + .2, w + .55, h, "#fff") if white else "") + ellipse(x, y, w, h, INK) + circle(x - .35, y - .8, .42, "#fff")
    return s


CAP = (inked("M2.4,6.8L4.2,1.4C6.6,.6 9.8,.6 12,1.4L13,5.6C10,5.6 5.4,5.4 2.4,6.8Z", "#202028", INK, .9) + path("M3.8,3.6L4.3,2.3C6.8,1.6 9.6,1.6 12.1,2.3L12.5,4C9.6,3.4 6.4,3.2 3.8,3.6Z", "#a83008")
       + path("M1.4,7.6C4,5.2 8.6,4.6 11.6,5.4C9.4,6.4 5,8.2 1.4,7.6Z", "#30303c") + rect(6.8, 1.8, 1.8, 1.6, "#f0f0f0", .4))


def link(hat=("#4c9c18", "#7ccc10"), hair=("#c89408", "#fff01c", "#f8c808"), ink=INK, cap=False):
    """Link's face; `cap`: in the engineer's, None: bareheaded (the cap is a picture of its own)."""
    head = "M1.7,9.8C1.4,5.6 4,3.2 8,3.2S14.6,5.6 14.3,9.8C14.2,13 11.8,14.9 8,14.9S1.8,13 1.7,9.8Z"
    s = inked("M1.9,9.4L.5,9.9L1.2,11.9L2.8,12.4ZM14.1,9.4L15.5,9.9L14.8,11.9L13.2,12.4Z", "#fcd8a0", ink, 1.1) + inked(head, hair[0], ink, 1.5)
    s += path("M3.1,10.4C3.4,8.4 5.4,7.6 8,7.6S12.6,8.4 12.9,10.4C13,13 11,14.2 8,14.2S3,13 3.1,10.4Z", "#fcd8a0") + path("M4.4,13.2C6,14 10,14 11.6,13.2C10.8,14 9.6,14.3 8,14.3S5.2,14 4.4,13.2Z", "#e89c48")
    s += eyes(5.4, 10.6, 10.7) + line("M7,13H9", "#b06428", .6)
    s += path("M1.9,9.6C1.9,6 4.6,4.4 8.4,4.6C12,4.8 14.2,6.8 14.1,9.8C13.9,11.4 13.6,12.2 13,12.8C13.1,10.8 12.6,9.4 11.4,8.2C11,9 10.6,9.4 9.8,9.7C10,8.8 9.8,8 9.2,7.4C8.2,9 5.8,9.8 4,9.6C3.4,10.6 3.2,11.6 3.2,12.8C2.3,12 1.9,11 1.9,9.6Z", hair[2])
    s += path("M3,8.4C3.8,6.4 6,5.4 9,5.6C8,7.4 5.6,8.6 3,8.4Z", hair[1])
    if cap is None:
        return s
    if cap:
        return s + CAP
    return (s + inked("M2.6,6.6C3.8,3.8 6.4,2.4 9.4,2.6C12.6,2.8 15,5 15.1,8.6L13.4,8.2C12.4,6 9.6,5 7,5.2C5.2,5.3 3.6,5.8 2.6,6.6Z", hat[0], ink, .9) + path("M4.4,4.9C6.4,3.4 9.6,3 11.8,4.2C9.6,4.2 7,4.2 4.4,4.9Z", hat[1]))


def zelda():
    hair = "M1.6,14.6C.8,11 1.2,2.4 8,2.4S15.2,11 14.4,14.6L12.4,14.8L12,12H4L3.6,14.8Z"
    return (inked(hair, "#e0a010", INK, 1.4) + path("M3.2,10.4C3.2,7.4 5,6 8,6S12.8,7.4 12.8,10.4S11,14 8,14S3.2,13.2 3.2,10.4Z", "#fcd8a0") + eyes(5.6, 10.4, 10.4, 1.1, 1.6)
            + path("M2.6,9.6C2.4,5.6 4.6,3.4 8,3.4S13.6,5.6 13.4,9.6C12,9.4 10.4,8.4 9.2,6.6C7.6,8.6 5,9.8 2.6,9.6Z", "#f8c828") + path("M4,6.8C5,4.8 7,4.2 9,4.4C8,6 6,7 4,6.8Z", "#fff468")
            + line("M3.4,6.2C5,4.6 11,4.6 12.6,6.2", "#c87808", .8) + circle(8, 5, .8, "#40b858", 'stroke="#806008" stroke-width=".3"') + path("M1.6,14.4C1.2,12.4 1.4,10.8 2,9.8L3,14.4ZM14.4,14.4C14.8,12.4 14.6,10.8 14,9.8L13,14.4Z", "#fff468") + line("M7.2,12.9H8.8", "#b06428", .6))


def engineer():
    return (inked("M1.6,14.4L3,10.6H13L14.4,14.4Z", "#f8f8f8", INK, 1.4) + path("M4.4,8.4H11.6V12C11.6,13.6 10,14.2 8,14.2S4.4,13.6 4.4,12Z", "#fcd8a0") + path("M4.6,10.4L6.6,10.2L7.4,11.8H8.6L9.4,10.2L11.4,10.4V12.6L9.6,13.4H6.4L4.6,12.6Z", "#a86c28", 'opacity=".85"')
            + inked("M3,2.8H13L12.2,7.6H3.8Z", "#2c8810", INK, 1.2) + path("M3.7,3.4H12.3L12.1,4.6H3.9Z", "#50b820") + rect(5.2, 3.8, 1, 1, "#ffd820", .3) + rect(9.8, 3.8, 1, 1, "#ffd820", .3) + path("M3.4,7.2H12.6L12,9.4H4Z", "#4c4030", f'stroke="{INK}" stroke-width=".8"') + line("M6,10.1H6.8M9.2,10.1H10", INK, .9))


def beedle():
    s = inked("M8,1.2C12.4,1.2 14,4.2 14.6,7.2C14.8,11.2 12,14.8 8,14.8S1.2,11.2 1.4,7.2C2,4.2 3.6,1.2 8,1.2Z", "#4c2800", "#fff", 2) + circle(1.8, 7.6, 1.2, "#8c6848") + circle(14.2, 7.6, 1.2, "#8c6848")
    s += path("M8,3.6C10.6,3.6 12.2,5.4 12.4,8.2C12.6,11.4 10.8,13.6 8,13.6S3.4,11.4 3.6,8.2C3.8,5.4 5.4,3.6 8,3.6Z", "#c09c84") + path("M4,6.2C4.6,4 6,3.2 8,3.2S11.4,4 12,6.2C10.4,5 9,4.8 8,5.4C7,4.8 5.6,5 4,6.2Z", "#8c6848")
    for x, d in ((5.7, 1), (10.3, -1)):
        s += ellipse(x, 6.7, 1.5, 1.25, "#fff", 'stroke="#c8c8a8" stroke-width=".4"') + circle(x + d * .55, 6.9, .72, INK) + line(f"M{x - d * 1.6},{5}L{x + d * 1.1},{5.5}", "#4c2800", .7)
    return s + path("M7,4.8H9L9.3,11.4C9.3,12.6 6.7,12.6 6.7,11.4Z", "#d07808") + line("M7.5,5.8V11", "#f09c30", .6) + line("M5.6,12.2C7,13.2 9,13.2 10.4,12.2", "#6c4028", .6) + circle(4.7, 10.2, .5, "#a87858") + circle(11.3, 10.2, .5, "#a87858")


def beedle_ph(rim):
    s = inked("M8,1.4C12.6,1.4 14.4,4.4 14.2,8C14.2,11.8 11.6,14.6 8,14.6S1.8,11.8 1.8,8C1.6,4.4 3.4,1.4 8,1.4Z", "#3c1c08", rim, 2.4) + path("M8,4C11,4 12.2,6 12.2,8.6C12.2,11.6 10.6,13.8 8,13.8S3.8,11.6 3.8,8.6C3.8,6 5,4 8,4Z", "#e8a868")
    s += path("M3.8,7C4,4.4 6,3.4 8,3.4S12,4.4 12.2,7C10.6,5.6 9,5.6 8,6.2C7,5.6 5.4,5.6 3.8,7Z", "#8c4c18")
    for x, d in ((6, 1), (10, -1)):
        s += ellipse(x, 7.4, 1.3, 1.1, "#fff") + circle(x + d * .3, 7.6, .65, INK) + line(f"M{x - d * 1.5},{5.6}L{x + d},{6.4}", "#3c1c08", .7)
    return s + path("M7.3,6.6H8.7L9.2,10.4C9.2,11.4 6.8,11.4 6.8,10.4Z", "#c87840") + path("M6,12C7.2,11.4 8.8,11.4 10,12C9.4,13.2 6.6,13.2 6,12Z", "#b82818")


def sad(tight):
    s = circle(8, 8.4, 6.3, "#f8c810", f'stroke="{INK}" stroke-width="1.3"') + path("M2.4,10C3.4,13 5.6,14 8,14S12.6,13 13.6,10C13,14 10.6,14.6 8,14.6S3,14 2.4,10Z", "#e08c08") + path("M3.6,6C4.6,3.8 6.4,3 8.4,3.2C6.8,3.8 5,4.8 3.6,6Z", "#fff070")
    s += line("M4,6L6.4,7L4,8M12,6L9.6,7L12,8", INK, 1) if tight else ellipse(5.4, 7, .95, 1.4, INK) + ellipse(10.6, 7, .95, 1.4, INK)
    return s + path("M4.6,12.2C5,9.6 11,9.6 11.4,12.2C9.6,11.2 6.4,11.2 4.6,12.2Z", "#702c08", 'stroke="#702c08" stroke-width=".8" stroke-linejoin="round"')


def skull(top="", c=("#f4f8f4", "#c4d0c8"), rim=INK, dark=INK):
    s = inked("M8,2.6C12,2.6 14.2,4.8 14,8C13.9,9.6 13,10.8 11.8,11.4V13.6H4.2V11.4C3,10.8 2.1,9.6 2,8C1.8,4.8 4,2.6 8,2.6Z", c[0], rim, 1.4)
    s += path("M14,8C13.9,9.6 13,10.8 11.8,11.4V13.6H4.2V12.4H10.4V10.6C12,9.8 12.8,7 12.4,4.4C13.6,5.4 14.1,6.6 14,8Z", c[1])
    s += ellipse(5, 8, 1.8, 1.7, dark, 'transform="rotate(12 5 8)"') + ellipse(11, 8, 1.8, 1.7, dark, 'transform="rotate(-12 11 8)"') + path("M8,9.4L9,10.8H7Z", dark) + line("M6.2,12V13.6M8,12V13.6M9.8,12V13.6", dark, .7)
    return s + top


def horned(rim=INK):
    return path("M1.6,.8L3.6,2.6C5,1.8 11,1.8 12.4,2.6L14.4,.8C14.6,2.6 14.2,4.4 13.2,5.6C10,4.4 6,4.4 2.8,5.6C1.8,4.4 1.4,2.6 1.6,.8Z", rim, f'stroke="{rim}" stroke-width=".7" stroke-linejoin="round"')


PIRATE = path("M.8,3.4L3.6,3.8C4,1.6 5.8,.8 8,.8S12,1.6 12.4,3.8L15.2,3.4C14.4,5.6 11.6,6.4 8,6.4S1.6,5.6 .8,3.4Z", INK, f'stroke="{INK}" stroke-width=".9" stroke-linejoin="round"') + line("M3,6.4L13.4,9.2", INK, .9)


# ---- what a face or a sign stands in -----------------------------------------------------------------------------------
def pin(inside, tail="down", fill="#fff", dark=INK):
    """A round white sign with its point down or up."""
    shape = "M8,.6C12.6,.6 15,2.8 15,6.2S12.8,11.6 9.6,12L7.6,15.6L6.6,12C3.2,11.6 1,9.6 1,6.2S3.4,.6 8,.6Z" if tail == "down" else "M8,15C12.6,15 15,12.8 15,9.4S12.8,4 9.8,3.6L7,.4L6.4,3.6C3.2,4 1,6 1,9.4S3.4,15 8,15Z"
    s = path(shape, dark, f'stroke="{dark}" stroke-width="1" stroke-linejoin="round" transform="translate(.4 .6)"') if dark else ""
    return s + path(shape, fill, f'stroke="{fill}" stroke-width=".8" stroke-linejoin="round"') + inside


def pointing(inside, arrow, bg="#fff", dark=INK):
    shape = "M9.4,2.2C13.4,2.2 15.4,5 15.4,8.4S13.4,14 9.4,14C6.6,14 4.8,12.8 3.8,11L.6,8.6L3.6,6C4.6,3.4 6.6,2.2 9.4,2.2Z"
    return (path(shape, dark, f'stroke="{dark}" stroke-width="1" transform="translate(.3 .8)"') if dark else "") + path(shape, bg, f'stroke="{bg}" stroke-width="1" stroke-linejoin="round"') + inside + path("M1,8.5L3,6.6V10.4Z", arrow, f'stroke="{arrow}" stroke-width=".6" stroke-linejoin="round"')


def burst(top, bottom, c=None, tip=None):
    """A white star, 16 wide, with an exclamation mark in the colour `c`; `tip`: the end of its long point."""
    m, h = 8, bottom - top
    y = lambda k: top + h * k
    star = f"M{m},{y(0)}L{m + 2},{y(.13)}L{m + 4.2},{y(.12)}L{m + 4.6},{y(.32)}L{m + 7},{y(.5)}L{m + 4.6},{y(.68)}L{m + 4.2},{y(.88)}L{m + 2},{y(.87)}L{m},{y(1)}L{m - 2},{y(.87)}L{m - 4.2},{y(.88)}L{m - 4.6},{y(.68)}L{m - 7},{y(.5)}L{m - 4.6},{y(.32)}L{m - 4.2},{y(.12)}L{m - 2},{y(.13)}Z"
    star += f"M{m + 2.6},{y(.8)}L{m},{tip}L{m - 2.6},{y(.8)}Z" if tip else ""
    s = path(star, INK, f'stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"') + path(star, "#fff", 'stroke="#fff" stroke-width=".5" stroke-linejoin="round"')
    return s + (path(f"M{m - 1.9},{y(.13)}H{m + 1.9}L{m + .8},{y(.62)}H{m - .8}Z", c, f'stroke="{c}" stroke-width=".5" stroke-linejoin="round"') + ellipse(m, y(.78), 1.25, max(.7, h * .075), c) if c else "")


def balloon(ch, c, tail=True):
    """A speech balloon with ! or ?."""
    shape = "M8,1.2C12.6,1.2 15,3.6 15,7.6S12.6,13.8 8,13.8C6.8,13.8 5.8,13.7 5,13.4L2.8,15.2V12C1.6,11 1,9.4 1,7.6C1,3.6 3.4,1.2 8,1.2Z"
    s = path(shape, INK, f'stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"') + path(shape, "#fff") + path("M14.6,7.6C14.6,11.4 12.4,13.4 8,13.4C10.8,12.4 13,10.4 13.4,6.8Z", "#d0d0d0")
    return s + sign(ch, c)


def sign(ch, c):
    if not ch:
        return ""
    if ch == "!":
        return path("M6.2,2.8H9.8L9.2,8.8H6.8Z", c, f'stroke="{c}" stroke-width=".7" stroke-linejoin="round"') + circle(8, 11.4, 1.35, c)
    return line("M5.2,5.2C5.4,2.6 10.8,2.4 10.8,5.4C10.8,7.2 8,7.2 8,9", c, 2.1) + circle(8, 11.6, 1.3, c)


def head(inside):
    """The round sign over someone, 24 x 24."""
    shape = "M12,2.6C17.4,2.6 21.4,6 21.4,10.8S17.4,18.6 12.6,19L9.6,22.6L9.2,18.8C5.2,18 2.6,14.8 2.6,10.8C2.6,6 6.6,2.6 12,2.6Z"
    return path(shape, INK, f'stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"') + path(shape, "#c0c0c0") + path("M12,3.4C17,3.4 20.6,6.4 20.6,10.8S17,17.8 12,17.8S3.4,15 3.4,10.8S7,3.4 12,3.4ZM9.2,17.6L9.8,21.8L12.4,18Z", "#fff") + inside


def person(w, gap, c, dark, arrows=False):
    """The sign of someone followed: a white T on the round sign; `gap` half the width of its stem."""
    m, k = w / 2, w / 32
    shape = f"M{m},{4.4 * k}C{m + 7 * k},{4.4 * k} {m + 12 * k},{9 * k} {m + 12 * k},{15.6 * k}C{m + 12 * k},{21 * k} {m + 8 * k},{25.6 * k} {m + 2.4 * k},{27.4 * k}L{m},{31 * k}L{m - 2.4 * k},{27.4 * k}C{m - 8 * k},{25.6 * k} {m - 12 * k},{21 * k} {m - 12 * k},{15.6 * k}C{m - 12 * k},{9 * k} {m - 7 * k},{4.4 * k} {m},{4.4 * k}Z"
    cid = f"pn{w}{int(gap * 10)}{int(arrows)}"
    s = path(shape, dark, f'stroke="{dark}" stroke-width="1.7" stroke-linejoin="round"') + f'<clipPath id="{cid}"><path d="{shape}"/></clipPath><g clip-path="url(#{cid})">' + rect(0, 0, w, 40, c[0]) + rect(0, 23.2 * k, w, 12, c[1])
    s += path(f"M0,0H{w}V{10 * k}H{m + gap + 1.6 * k}V{40 * k}H{m - gap - 1.6 * k}V{10 * k}H0Z", c[2]) + path(f"M0,0H{w}V{9 * k}H{m + gap}V{24 * k}L{m + gap + 1.6 * k},{40 * k}H{m - gap - 1.6 * k}L{m - gap},{24 * k}V{9 * k}H0Z", "#fff") + "</g>"
    if arrows:
        a = "M0,3.6L4.6,0V2.2H7V5H4.6V7.2Z"
        s += group(path(a, "#a8e808", 'stroke="#587800" stroke-width=".5"'), 5, 13) + group(path(a, "#a8e808", 'stroke="#587800" stroke-width=".5"'), 27, 13, 1, "scale(-1 1)")
    return s


def small(s):
    return f'<g transform="translate(-1.36 -1.6) scale(1.17 1.25)">{s}</g>'


# ---- tools and signs ----------------------------------------------------------------------------------------------------
def label(s, x0, x1, base, size, fill, ink, width=2.4):
    return text(s, x0, x1, base, size, fill, ink, width, bold=.55)


def pen(c, ink, shade):
    """A fountain pen, 32 x 35, its nib at the lower left; c: barrel dark, barrel, its light, nib, nib's light."""
    barrel = "M11.8,23.2L21.4,11.4C23.4,9.4 27,11.8 25.6,14.4L16,26.4Z"
    nib = "M4.4,32.4L5.2,25.8C6.4,23.4 9.6,22.4 12.6,23.8C15.4,25.6 15.2,28.6 13.2,30.6C11.2,32.4 7.6,32.8 4.4,32.4Z"
    s = path(barrel + nib, shade, f'transform="translate(1.5 1.3)" stroke="{shade}" stroke-width="1.4" stroke-linejoin="round"')
    s += inked(barrel, c[0], ink, 1.7) + path("M12.8,23.2L22,12C23,11 24.6,11.6 24.8,12.8L15.2,24.8Z", c[1]) + line("M14.4,21.8L21.8,12.9", c[2], 1)
    return s + inked(nib, c[3], ink, 1.7) + path("M5.6,30.6L6.2,26.4C7.4,24.6 9.4,24 11.4,24.8C9,25.8 7,28 5.6,30.6Z", c[4]) + line("M5,31.8L9.6,27.8", ink, .8) + circle(10, 27.4, 1, ink)


def rubber(c, ink, shade, k=1):
    """An eraser, 24 x 22: its sleeve, the sleeve's dark side, its light, the rubber, the rubber's shade."""
    whole = "M9.4,1.4H15.4L21.6,8.2L13.4,19.4C10.4,20.6 7.2,20.4 5.2,18.4L1.6,14.4C1,12.8 1.4,11.6 2.4,10.4Z"
    s = path(whole, shade, f'transform="translate(1.2 1.6)" stroke="{shade}" stroke-width="1.4" stroke-linejoin="round"') + inked(whole, c[3], ink, 1.7) + path("M1.8,13.2L5.6,17.4L8,14.4L12.6,19.8C10,20.4 7,20.2 5.2,18.4L1.6,14.4Z", c[4])
    return s + path("M4.4,8.4L9.4,2.2L18.8,12.2L13.4,19.2C12.8,19.4 12.4,19 12,18.4Z", c[1]) + path("M5.8,8L9.8,3L17,10.4L12.4,16Z", c[0]) + line("M7,7.8L10,4", c[2], 1)


def updown(c, rim, back):
    """The floor picker: two white arrows on red round an opening."""
    s = rect(3.2, 3.2, 26.8, 28.4, INK, 2) + rect(1.6, 1.4, 26.6, 28.6, rim, 2.4) + rect(2.6, 2.4, 24.6, 26.6, "#fff", 1.6) + rect(3.6, 3.4, 22.6, 24.6, c, .8)
    s += rect(4, 10, 21.8, 11.8, back, 2, 'data-cut="0"')
    return s.replace(' data-cut="0"', "") + path("M14.9,4.6L18.4,8.2H11.4ZM14.9,27L18.4,23.6H11.4Z", "#fff", 'stroke="#fff" stroke-width=".5" stroke-linejoin="round"') + rect(5.4, 11.4, 19, 9, "#000", 1.2, 'data-cut="1"')


def arrow_sign(c, rim, down):
    s = rect(2, 3, 28.4, 13.2, INK, 2) + rect(.6, 1, 28, 13.6, rim, 2) + rect(1.4, 1.8, 26.4, 12, "#fff", 1.6) + rect(2.5, 2.9, 24.2, 9.8, c, .9)
    return s + path("M14.6,5.2L20,10.8H9.2Z" if not down else "M14.6,10.8L20,5.2H9.2Z", "#fff", 'stroke="#fff" stroke-width=".7" stroke-linejoin="round"')


def floor(label_, on, c=None):
    """A floor's sign: brown, or gold where one is."""
    s = rect(3, 3, 27, 13, INK, 1.8)
    if on:
        s += rect(1.8, .9, 26.6, 13.6, c[0], 2.4) + rect(3.2, 2.3, 23.8, 10.8, "#ffe000", 3) + rect(5.6, 4, 19, 7.4, "#fff08c", 2.6)
        ink = c[1]
    else:
        s += rect(1.8, .9, 26.6, 13.6, "#744010", 2) + rect(2.7, 1.8, 24.8, 11.8, "#a06030", 1.4) + rect(3.6, 2.7, 23, 10, "#cc9444", 1)
        ink = "#6c3c0c"
    for ch, x in zip(label_, (7.6, 17.6) if label_[:1] == "B" else (6.6, 16.8)):
        s += text(ch, x, x + 5.6, 11.8, 9.4, ink, ink, 0, bold=.9) if ch != " " else ""
    return s


def storey(n, on, c):
    """The number on a floor's sign, 8 x 8."""
    ink = c[1] if on else "#6c3c0c"
    return text(n, 1.3, 6.7, 8, 9.2, ink, ink, 0, bold=.9) if len(n) == 1 else text(n, .5, 7.5, 8, 9.2, ink, ink, 0, bold=.5)


def back(plate, arrow, shadow=True):
    """The way back, a turned arrow; plate: rim, light, base, shade; arrow: ink, colour, its light."""
    s = (rect(3, 4.4, 27.6, 27, INK, 3.2) if shadow else "") + rect(1.9, 2.3, 27.4, 27.6, plate[0], 3) + rect(2.9, 3.3, 25.4, 25.6, plate[1], 2.2) + rect(5, 5.4, 23.3, 23.5, plate[3], 2) + rect(5, 5.4, 21.6, 21.6, plate[2], 1.4)
    turn = "M13.6,8.6L5.4,17.4L13.6,25.6V20.6H20.4C27.4,20.2 27.4,8 20,6.8L16.2,10.8C20.6,10.6 21.4,14.8 18,15H13.6Z"
    return s + path(turn, plate[3], 'transform="translate(1.2 1.6)"') + inked(turn, arrow[1], arrow[0], 1.3) + path("M17.2,10.2L20.2,7.2C22.4,7.8 24,9 24.6,11C23.2,10.4 21.6,10.4 20.6,11.2C19.6,10.4 18.6,10.2 17.2,10.2Z", arrow[2])


def banner(s, x0, x1, c, size=15, base=21.6):
    """A button with a word on it, 80 x 32; c: rim, shade, body, the word's ink, the word."""
    rim, shade, body, ink, word = c
    return (rect(0, 2, 80, 30, rim, 1.8) + rect(1, 3, 78, 28, body, 1.2) + rect(2, 4, 76, 26, rim, .8) + rect(3, 5, 74, 24, shade, .5) + rect(4, 6, 72, 22, body, .4)
            + text(s, x0, x1, base, size, word, ink, 3, bold=.6))


def frame(w, h, c, hole=False):
    """The Collection's box with its cut corners; c: rim, light, inside."""
    k = 5.4

    def cut(i):
        a, b, r, t = i, i, w - i, h - i
        return f"M{a + k},{b}H{r - k}L{r},{b + k}V{t - k}L{r - k},{t}H{a + k}L{a},{t - k}V{b + k}Z"
    s = path(cut(0), c[0]) + path(cut(1), c[1]) + path(cut(2), c[2])
    return s + (path(cut(3), "#000", 'data-cut="1"') if hole else "")


def corners(w, h, c):
    s = ""
    for x, y, a, b in ((0, 0, 1, 1), (w, 0, -1, 1), (0, h, 1, -1), (w, h, -1, -1)):
        s += f'<g transform="translate({x} {y}) scale({a} {b})">' + path("M0,0H8V5H5V8H0Z", "#703c14") + path("M1,1H7V4H4V7H1Z", c) + "</g>"
    return s


def pill(c, point=False):
    """A tab, 128 wide: its edge, its colour and the shade under it."""
    body = "M13,0H115C122,.6 125.4,6 125.4,13S122,25.6 115,26H" + ("71L64.4,33.4L57,26H" if point else "") + "13C6,25.6 2.8,20 2.8,13S6,.6 13,0Z"
    return (path(body, "#6c4c28", 'transform="translate(1.2 1.4)"') + path(body, c[0]) + rect(5, 2, 118.4, 22, c[1], 11))


def chevron(x, c, ink, left):
    d = f"M{x},11L{x + 4.6},16.5L{x},22" if not left else f"M{x + 4.6},11L{x},16.5L{x + 4.6},22"
    return line(d, ink, 9.6) + line(d, c, 4.6, 'style="stroke-linejoin:miter"')


# ---- small things on the maps, 8 x 8 and 16 x 8 --------------------------------------------------------------------------
def ladder(up, c):
    s = rect(0, -1, 8, 10, c[0]) + rect(1, -1, 6, 10, c[1]) if up else rect(0, -1, 8, 9, c[0]) + rect(1, -1, 6, 8, c[1])
    return s + "".join(rect(1 if not up else 2, y, 6 if not up else 4, 1, c[2]) for y in ((0, 2, 4, 6) if up else (1, 3, 5))) + (rect(1, -1, 1, 10, c[3]) + rect(6, -1, 1, 10, c[3]) if up else "")


def stairs(c, closed, flip):
    s = ""
    if closed:
        s = rect(2, 0, 11, 7, c[0]) + rect(3, 1, 9.4, 5, INK) + "".join(rect(x, 5.4 - i, 1.5, .6 + i, c[2 + i % 2]) for i, x in enumerate((5, 6.5, 8, 9.5, 11)))
    else:
        s = "".join(rect(3 + i * 2, .6 + i * 1.3, 2.05, 8, c[2 + i % 2]) for i in range(5)) + path("M3,3L12.8,8.2H3Z", c[1]) + rect(2, 0, 1.1, 8, c[0])
    return f'<g transform="translate(16 0) scale(-1 1)">{s}</g>' if flip else s


def flame(a, b, c, x=4, k=1):
    return group(path("M0,-3.8C.6,-2.2 2.4,-1 2.4,1C2.4,2.6 1.2,3.4 0,3.4S-2.4,2.6 -2.4,1C-2.4,0 -1.6,-.4 -1.4,-1.4C-.6,-1.8 -.2,-2.6 0,-3.8Z", a) + path("M.2,-2C.8,-1 1.6,-.2 1.5,1C1.4,2.2 .7,2.6 0,2.6S-1.4,2 -1.3,1C-1.2,.2 -.2,-.6 .2,-2Z", b) + ellipse(.1, 1.5, .55, .8, c), x, 4, k)


def chest(a, b, lock):
    return rect(0, 1, 8, 7, INK, .5) + rect(1, 1.8, 6, 5.2, b, .3) + rect(2, 1.8, 4, 5.2, a) + rect(2, 1.8, 4, 1.4, "#fff", 0, 'opacity=".25"') + rect(3, 3.6, 2, 1.3, lock, .2)


def orb(a, b, c):
    return circle(4, 4, 3.9, a) + circle(4, 4, 3.1, b) + circle(4, 3.8, 1.7, c)


def blast(a, b):
    import math
    p = lambda r0, r1, n=16: "M" + "L".join(f"{8 + (r0 if i % 2 else r1) * math.sin(math.pi * i / n * 2):.2f},{8 - (r0 if i % 2 else r1) * math.cos(math.pi * i / n * 2):.2f}" for i in range(n)) + "Z"
    return path(p(4.6, 7.3), a, f'stroke="{a}" stroke-width=".8" stroke-linejoin="round"') + path(p(3.8, 5.6), b, f'stroke="{b}" stroke-width=".6" stroke-linejoin="round"')


def key(x, white):
    bow = circle(x, 4.7, 2.6, "none", 'stroke="{0}" stroke-width="{1}"')
    shaft, bits = f"M{x},7.6V12.4", f"M{x + .4},9.4H{x + 2.4}M{x + .4},12H{x + 2.4}"
    s = ""
    for c, w in ((("#fff", 7.4),) if white else ()) + ((INK, 4.6),):
        s += bow.format(c, w) + line(shaft, c, w) + line(bits, c, w - .8)
    return s + bow.format("#8c9890", 2.2) + line(shaft, "#8c9890", 2.1) + line(bits, "#8c9890", 1.4) + f'<path d="M{x - 2.4},5A2.6,2.6 0 0 1 {x + .8},2.4" fill="none" stroke="#e8f0ec" stroke-width="1"/>' + line(f"M{x - .5},7.8V12.2", "#d4dcd8", .8)


def tear(a, b, c, rim="#8c6420"):
    d = "M4.6,1.6L6.6,1.4C7.4,3.6 13.4,5.4 13.6,9.6C13.6,12.8 11,14.6 7.8,14.6S2,12.8 2,9.4C2.2,6 4.8,5 4.6,1.6Z"
    return path(d, INK, f'stroke="{INK}" stroke-width="1.6" stroke-linejoin="round" transform="translate(.4 .5)"') + path(d, rim, f'stroke="{rim}" stroke-width="1.6" stroke-linejoin="round"') + path(d, "#fff") + path("M5.6,2.6C6.6,5 12.6,6.4 12.7,9.8C12.6,12.4 10.4,13.6 7.8,13.6S2.9,12.4 3,9.6C3.2,6.6 5.6,6 5.6,2.6Z", a) + path("M5.8,3.8C6.4,6.6 10.4,7 10.4,9.8C10.2,11.8 8.4,12.6 6.6,12.2C4.4,11.8 3.6,10.6 3.8,9.4C4,7 6,6.6 5.8,3.8Z", b) + circle(6, 8.6, 1.5, c)


def eye(outer, ring, middle, h=0):
    """A watching eye's sign; h: how far it is opened."""
    top = 4.6 - h
    s = line("M7.8,12V15.4", INK, 1.6) + circle(7.8, 13.4, 1.1, "#187c4c", f'stroke="{INK}" stroke-width=".7"') + rect(3.4, top - .4, 8.8, 12.4 - top, INK, 4.2) + rect(4.2, top + .4, 7.2, 10.8 - top, outer, 3.5)
    return s + rect(5.2, top + 1.6, 5.2, 8.6 - top, ring, 2.4) + rect(6.2, top + 2.5, 3.2, 6.6 - top, middle, 1.5) + ellipse(7.8, 7.8 - h / 2, .75, .75 + h * .35, INK)


def rings(d, n):
    return circle(d / 2, d / 2, d / 2 - .8, "none", 'stroke="#fff010" stroke-width="1.2"') + (circle(d / 2, d / 2, d / 2 - 3.2, "none", 'stroke="#fff010" stroke-width="1"') if n > 1 else "")


def phantom(c, horns, red=False):
    """A Phantom's helmet; c: dark, colour, light; `red`: it has seen someone."""
    dark, mid, light = c
    s = {"up": inked("M3.6,6.4C1.2,6 .9,3.6 1,.9C2.6,2 4.6,3.4 5,4.8ZM12.4,6.4C14.8,6 15.1,3.6 15,.9C13.4,2 11.4,3.4 11,4.8Z", mid, INK, 1.2), "side": inked("M3.4,7.6C.6,7.4 .6,5 1,2.9L4.8,4ZM12.6,7.6C15.4,7.4 15.4,5 15,2.9L11.2,4Z", mid, INK, 1.2),
         "down": inked("M3.4,4.6C1,4.4 .8,7 1,9C2.6,8.6 3.8,8 4.2,7ZM12.6,4.6C15,4.4 15.2,7 15,9C13.4,8.6 12.2,8 11.8,7Z", mid, INK, 1.2)}[horns]
    s += inked("M8,2.8C11.6,2.8 13.4,4.8 13.4,8.4V13.2C11.6,14.6 4.4,14.6 2.6,13.2V8.4C2.6,4.8 4.4,2.8 8,2.8Z", mid, INK, 1.4) + path("M12.8,8.4V12.8C11.8,13.6 10.2,13.9 9,14V4C11.6,4.6 12.8,6 12.8,8.4Z", dark) + path("M3.6,8C3.8,5.4 5.4,4 7.4,3.6L7.2,8Z", light)
    s += path("M4.2,8.4H11.8L11.2,10.8H9.2V14.2H6.8V10.8H4.8Z", INK, f'stroke="{INK}" stroke-width=".6" stroke-linejoin="round"')
    return s + (line("M5.2,9.5H6.8M9.2,9.5H10.8", "#ff3048", 1.3) if red else "") + line("M8,3.4V7.6", light, .8)


def fire_skull(a, b, c):
    return (inked("M7,.6C8,3 12.6,5 13.2,9.4C13.4,11.4 12.4,12.4 11.4,12.8V15.4H4.6V12.8C3.4,12.4 2.6,11.2 2.8,9.2C3.2,6 7,4.4 7,.6Z", b, a, 1.4) + path("M7.4,2.6C8.4,4.6 10.4,5.6 10.8,8C9.4,9 5.6,9.4 4.4,8.4C5,6.4 7.2,5.4 7.4,2.6Z", c)
            + ellipse(5.6, 10, 1.6, 1.5, INK) + ellipse(10.4, 10, 1.6, 1.5, INK) + path("M8,11.6L8.7,12.8H7.3Z", INK) + line("M6.6,13.8V15M8.6,13.8V15M10.2,13.8V15", INK, .7))


def padlock():
    return rect(1, 0, 14, 15, "#fff", 4.4) + rect(2, .9, 12, 13.2, "#5c3828", 3.6) + path("M5.2,5V3.6C5.2,2 10.8,2 10.8,3.6V5Z", "#fff") + rect(3, 5, 10, 8, "#c88c08", 1) + rect(3, 5, 10, 2, "#f8d020", .8) + circle(8, 8.4, 1.4, INK) + path("M7.4,8.8H8.6L9.4,11.6H6.6Z", INK)


def gate(c):
    dark, mid, light = c
    return (inked("M2.8,15.8L3.4,8H12.6L13.2,15.8H10.4V10.4H5.6V15.8Z", mid, "#2c1400", 1.2) + inked("M8,.9L15,8L13.2,9.4C10.4,6.9 5.6,6.9 2.8,9.4L1,8Z", mid, "#2c1400", 1.2) + path("M8,1.8L2.2,7.8L3,8.4L8,4Z", light) + path("M8,1.8L13.8,7.8L13,8.4L8,4Z", dark)
            + path("M4.6,9.4C6.4,7.6 9.6,7.6 11.4,9.4L10.8,10.4C9.4,9.2 6.6,9.2 5.2,10.4Z", "#c4a060"))


def cave():
    return (inked("M3.4,8.4C3.4,5.6 5.4,4.4 8,4.4S12.6,5.6 12.6,8.4L11,11.6H5Z", "#806048", "#301800", 1.1) + path("M4.2,8C5,6.8 6,9.6 6.8,11.4H5.2Z", "#b09070") + path("M6,5.4H10L10.8,7.4L8,8.4L5.2,7.4Z", "#e8c81c") + ellipse(8, 5.9, 1.6, .8, "#fff820")
            + circle(4.8, 8.5, .55, "#e8c81c") + circle(6.5, 8.7, .45, "#e8c81c") + circle(9.5, 8.7, .45, "#e8c81c") + circle(11.2, 8.5, .55, "#e8c81c") + path("M6.8,11.8V10.2C6.8,8.8 9.2,8.8 9.2,10.2V11.8Z", "#301800"))


def round_arrow(turn, c):
    ring, arrow, dark = c
    return circle(8, 8, 7.3, INK) + circle(8, 8, 6.6, ring[0]) + circle(7.7, 7.6, 5.9, ring[1]) + circle(8, 8, 5, "#fff", f'stroke="{dark}" stroke-width=".6"') + f'<g transform="rotate({turn} 8 8)">' + path("M8,4.6L11.4,9.6H4.6Z", arrow, f'stroke="{arrow}" stroke-width=".6" stroke-linejoin="round"') + "</g>"


# ---- the player's train on the Rail Map, 16 x 16 --------------------------------------------------------------------------
def engine_side(squash, lamp):
    """Facing left; `squash`: how far the body has sunk."""
    y = squash
    s = path("M5.4,.2H10.4L9.2,3.4H6.8Z" if not squash else f"M5.4,{y}H9.8V{y + 3}H5.4Z", "#6c5450", 'stroke="#301800" stroke-width=".9" stroke-linejoin="round"')
    s += inked(f"M11.6,4.6L12.8,4V{5.4 + y / 2}L15,{5.6 + y / 2}V{8 + y / 2}H13.6L13.8,12L12,14.4H4L1,13.6L.7,11Z", "#301800", "#301800", .9) + inked(f"M1.6,{4.6 + y / 2}C2.6,{3.4 + y / 2} 4,{3.2 + y / 2} 6,{3.2 + y / 2}H11V11.6H4L.9,9.6Z", "#0c80e8", "#083c78", .9)
    s += path(f"M4.6,{4 + y / 2}H10.2V9.8H7Z", "#10acff") + rect(10.4, 3.4 + y / 2, 1.3, 8.8 - y / 2, "#b0a4a4", .4) + circle(9.2, 6.6 + y / 2, .5, "#dce4e4") + circle(9.2, 8.6 + y / 3, .5, "#dce4e4") + circle(9.2, 10.6, .5, "#dce4e4")
    a, b, c = lamp
    s += circle(2.9, 6.2 + y * .6, 2.3, a, 'stroke="#083c78" stroke-width=".5"') + circle(2.9, 6.2 + y * .6, 1.5, b) + circle(3, 6.2 + y * .6, .85, c)
    s += inked("M.7,9.4H5.6L7.2,11.2L5.4,13.4H1.2Z", "#f4f0f0", "#6c5450", .7) + line("M2.2,10.4V12.4M3.7,10.4V12.4M5.2,10.6V12.2", "#301800", .8)
    return s + line("M7.2,13.6L8.8,12.2", "#e03c10", 1.1) + circle(11.7, 13.4, .7, "#e03c10")


def engine_up(squash, lamp):
    """Facing up."""
    y = squash
    a, b, c = lamp
    s = inked(f"M11.4,{6 + y / 2}L14.4,{5.6 + y / 2}L15,8.6L13.4,10H11ZM3.6,4L1.6,8L1.2,12L4,13.4L7.6,15.2H10.4L12.4,12.6L4,11Z", "#301800", "#301800", .9) + path(f"M13,{6.4 + y / 2}H14.4V7.8H13Z", "#6c5450")
    s += inked(f"M4,6.6L7,1.4H11C12,2.4 12.3,3.4 12.3,5V11H3.8Z", "#0c80e8", "#083c78", .9) + path("M6.4,6.4L10.4,5.4V9.6H5Z", "#10acff") + rect(3.8, 11, 8.4, 1.1, "#b0a4a4", .4) + circle(5.8, 9.7, .5, "#dce4e4") + circle(7.8, 9.7, .5, "#dce4e4") + circle(9.8, 9.7, .5, "#dce4e4")
    s += circle(9.6, 2.9, 2.3, a, 'stroke="#083c78" stroke-width=".5"') + circle(9.6, 2.9, 1.5, b) + circle(9.6, 2.9, .85, c)
    return s + inked("M2.6,1.2L6.4,.9V5.4L4.6,6.4L2.4,5.4Z", "#f4f0f0", "#6c5450", .7) + line("M3.4,2.4H5.6M3.4,3.8H5.6M3.4,5.1H5", "#301800", .8) + line("M2.2,8.2L3,9.4", "#e03c10", 1) + circle(1.8, 11.6, .6, "#e03c10")


LAMPS = (("#ffe810", "#f8a808", "#d83810"), ("#ffe010", "#f89008", "#d83810"), ("#f8a808", "#ff8810", "#602808"), ("#f89808", "#ff6810", "#301800"))


def old_engine(turn):
    """The list's brown engine: from the side, and standing on its end."""
    s = (inked("M4.4,.8H8.6L8,3V6H5V3Z", "#505c54", INK, 1.1) + path("M5.4,1.2H7L6.8,5.4H5.6Z", "#98a49c") + inked("M9.4,5H14.6V12H9.4Z", "#744408", INK, 1.1) + rect(9.2, 3.6, 6, 1.8, "#d05008", .5, f'stroke="{INK}" stroke-width=".8"') + rect(10.6, 6.6, 2.4, 2.4, "#401c14", .3)
         + inked("M1.8,6.4H10V11.6H1.8Z", "#b07828", INK, 1.1) + path("M2.4,6.9H9.6V8.2H2.4Z", "#d8a048") + rect(1, 7, 1.6, 4.4, "#8c9890", .4) + rect(1.6, 10.4, 12.4, 1.4, "#f87808", .5)
         + "".join(circle(x, 13.2, 1.9, INK) + circle(x, 13.2, 1.2, "#98a49c") + circle(x, 13.2, .45, INK) for x in (4.4, 8.2, 12.2)) + line("M4.4,13.2H12.2", "#d4dcd8", .6))
    return f'<g transform="translate(0 16) rotate(-90) scale(-1 1) translate(-16 0)">{s}</g>' if turn else s


# ---- the larger items ----------------------------------------------------------------------------------------------------
def note(c, spiral):
    dark, mid, light = c
    d = "M12.6,3.8L22,10.6V18.4L15.6,14.2V22C15.6,26 12,28.6 8,28.6S1.6,26 1.6,22.4S5,16.4 8.6,16.2C10,16.2 11.2,16.4 12.2,17Z"
    return path(d, INK, f'transform="translate(1 1.8)" stroke="{INK}" stroke-width="1.6" stroke-linejoin="round"') + inked(d, mid, dark, 1.4) + path("M13.6,5.4L21.2,11V16.6L13.8,11.8Z", light) + line("M9,20C11.6,20 12.2,24.6 8.6,25C5,25.2 4.2,20.4 7.4,18.8M9,22.4C8,22 7.4,22.6 7.8,23.2", spiral, 1.2)


EDGE = "M9,2C21,5 33,7.2 46.8,8.8C43.6,17.6 41,26.4 39.2,35.6C27.6,32.2 14.4,29.6 1.4,28.2C4.8,19.6 7.4,10.8 9,2Z"


def letter():
    return (path(EDGE, "#fff4d8") + path("M9,2C21,5 33,7.2 46.8,8.8C40,13.4 31,17.4 24,18.4C18,14.6 12.6,8.6 9,2Z", "#e4dcc0")
            + path("M12,4C20,6.4 32,8.6 43,9.8C36,13 29,15.6 24,16.2C19.6,13.4 15.4,9 12,4Z", "#d8d8b0")
            + path("M46.8,8.8C43.6,17.6 41,26.4 39.2,35.6C37.6,35.2 36.8,34.8 36.6,34C36,28 37.4,23.4 40.2,19C42.6,15.2 45,11.6 46.8,8.8Z", "#ccc49c")
            + path("M4,28.9C14,26.8 22,27.4 28,29.6C32.6,31.4 36.4,33.6 39.2,35.6C27.6,32.2 16,30 4,28.6Z", "#ccc49c")
            + line("M47,8.9C40,13.6 31,17.6 24.6,18.6M9,2C12.4,8.6 15,12.6 17.6,15.4", "#b8b098", .9)
            + path(EDGE, "none", 'stroke="#18100c" stroke-width="1.3" stroke-linejoin="round"')
            + path("M18.4,12.4C21,11.6 23.6,12.2 25.4,13.4C27,15.4 27,18 25.6,20C24.8,22.4 22.4,23.6 19.6,23.2C17,23.4 14.6,22.6 14.4,20.6C15.4,18.8 15,16.6 15.8,14.8C16.4,13.4 17.2,12.6 18.4,12.4Z", "#04381c")
            + path("M18.6,13.2C21,12.4 23.2,12.8 24.8,14C26.2,15.6 26.2,17.8 25,19.6C24,21.8 22,22.6 19.6,22.3C17.4,22.4 15.6,21.8 15.3,20.4C16.2,18.6 15.8,16.8 16.6,15.2C17,14 17.6,13.4 18.6,13.2Z", "#38980c")
            + line("M22.4,18.8C21.4,19.6 20,18.8 20.4,17.4C21,15.8 23.8,16.2 23.8,18.4C23.6,20.8 20,21.4 18.4,19.6C16.8,17.4 18,14.8 20.4,14.2", "#0c6420", .95))


def flute():
    """The Spirit Flute: a row of pipes under a leather band, with a tassel at either end."""
    ink, wood, dark, gold, bone, shade = "#200808", "#78401c", "#582c18", "#d88c18", "#fff0c8", "#f0d06c"
    s = path("M42,2.4H51L58,4.2L62,5.4L66,9.4L69,13.4L69.4,31L66,37L60,42.6L56,43.6L55,46.6H50.4L46.4,43L44,36.6L36.4,38.6L35,43.4L30.4,44.4L29,48.4H23L19.4,44.6L20.4,36L23.4,28L16.4,34.6L15,37L9,38L3,34L1.4,31.6V27L3,25.4H9L15,24L19,18.6V13L25,7L30,4.2Z", ink, f'stroke="{ink}" stroke-width="1.6" stroke-linejoin="round"')
    # the pipes above the band
    for x, y in ((32, 6), (37.4, 5), (42.4, 4), (47.6, 4), (53, 5), (58, 6.6)):
        s += path(f"M{x - 2.3},14V{y + 1.6}Q{x},{y - 1.2} {x + 2.3},{y + 1.6}V14Z", bone) + path(f"M{x + 1},14V{y + .5}Q{x + 1.8},{y + .8} {x + 2.3},{y + 1.6}V14Z", shade)
    # the band, wider at the ends
    band = "M20.6,14.4C22.6,11 26,8.4 30,8.2C35,12.4 41,13 45,12.8C51,12.8 57,11 61.4,8.2C65,9.4 67.4,12.4 68,15.6C64,18.4 57,19.4 52,19.2C44,20.4 34,20 27,18.6C24,17.6 21.6,16.4 20.6,14.4Z"
    s += path(band, wood) + path("M24,12.6C26,10.4 28,9.4 30,9.6C35,13.4 41,14.2 45,14C51,14 57,12.4 61.2,9.8C63.6,10.8 65,12 66,13.8C58,16 52,16.2 45,16.2C37,16.4 29,15.6 24,12.6Z", dark)
    s += line("M21,14.8C27,18.2 36,19.4 45,19.2C54,19.2 62,18.2 67.6,15.8", gold, 1.1) + line("M28.2,12.8C28.4,11.2 30.4,11.2 30.4,12.6M57.8,12.6C58.2,11 60.6,11 60.8,12.6C60.8,13.6 61.6,13.8 62,13.4", gold, .9)
    s += line("M26,18.8L27.6,17.2L29.4,19.2L31.4,17.6L33.4,19.8L35.6,17.8L37.4,20M44,19.8L45.8,17.8L47.8,20L50,17.8L51.8,19.6L54,17.6L56,19.2", gold, .7)
    s += path("M40.8,11.9H45.2V13H40.8Z", "#60bcc0")
    # the pipes below it: top x, foot x, foot y, half width, the ring at the foot
    for a, b, y, w, c, c2 in ((58.2, 58, 28.6, 2.6, "#184c4c", "#205c78"), (51.8, 51.2, 30.4, 2.7, "#9c8c20", gold), (45.4, 44.4, 32.4, 2.8, "#78401c", gold), (39.4, 37.8, 36, 2.9, "#205c78", "#30a4ac"), (33.6, 31, 40.4, 3, "#9c8c20", "#60bcc0"), (28, 24.4, 45, 3, "#9c8c20", "#d8c45c")):
        s += path(f"M{a - w},21H{a + w}L{b + w},{y}Q{b},{y + 1.6} {b - w},{y}Z", bone, f'stroke="{ink}" stroke-width=".5"') + path(f"M{a + w * .35},21H{a + w}L{b + w},{y}Q{b + w * .7},{y + .7} {b + w * .3},{y + .8}Z", shade)
        s += path(f"M{b - w + .15},{y - 3.4}H{b + w + .1}L{b + w},{y}Q{b},{y + 1.6} {b - w},{y}Z", c2) + path(f"M{b - w + .9},{y - 2.5}H{b + w - .7}L{b + w - .8},{y - .4}Q{b},{y + .6} {b - w + .8},{y - .4}Z", c)
    s += path("M36.4,19.4L39,18.4L39.4,21.4L43,21.8L42.4,23.4L39,23L37.4,24L36.6,21.8Z", "#30a4ac")
    # the tassels: cord, bead, cord, knot, tail
    s += line("M23.6,19.4L22,21.4L19.8,24L15,27.8", "#205c78", 2.6) + line("M22.8,20L20.2,23.2", "#e8c868", 2.2) + line("M15,25.8L11,28.6", wood, 3) + path("M12,29.2L9,27.4L3.6,26.8C2.8,28.4 4,29 3.2,30.6C3.8,31.8 3,32.8 4,33.6L6,33L7,34.6L9,33L12,31Z", "#30a4ac") + path("M12,29.2L8,29L6.6,30.6L9,31.4L7,34.6L9,33L12,31Z", "#184c4c") + line("M4.6,27.6H8.2", "#60bcc0", 1)
    s += line("M66,19.4V31L58.6,34.4", "#205c78", 2.8) + line("M66,21.6V28", "#e8c868", 2.8) + line("M66,23.6V26", wood, 2.8) + line("M65.4,29.6L59,33.8", "#184c4c", 1.2) + line("M57,33.6L54,36", wood, 3) + path("M56,36.4L54,35.4L48.4,35.6C48,37 46.4,37.6 46.4,39L47.4,41.8L49.2,41.6L49.4,43.6L51.2,43.4L51.8,41.6L52.4,43.6L54,43.4L54.4,40Z", "#30a4ac") + path("M56,36.4L53,37L51,39L52.4,43.6L54,43.4L54.4,40Z", "#184c4c") + line("M48.4,39.8L50.6,42.4", "#60bcc0", 1.1)
    return s


def grow(s, k, x=0, y=0):
    return group(s, x, y, k)


def ph():
    d = {}
    face = link(("#2c7414", "#40a010"), ("#a87c10", "#fff448", "#e8c810"))
    d["link"], d["link_pin"] = group(face, 0, -1.6), pin(group(face, 2.6, .6, .68), dark=None)
    d["link_there"] = pointing(group(face, 4, 1.9, .7), "#2c7414", dark=None)
    d["skull"], d["skull_pirate"] = group(skull("", ("#fff", "#b8e0f4")), 0, -.8), skull(PIRATE, ("#fff", "#b8e0f4"))
    d["skull_pin"] = pin(group(skull(horned(), ("#d8f0fc", "#98c4d8")), 2.7, .4, .66), dark=None)
    d["key"], d["key_white"] = key(3.8, False), key(5.2, True)
    red = ("#840c20", "#b01830", "#f06070", "#f8d820", "#fff8a0")
    d["memo"] = pen(red, "#3c1c08", "#8c5008") + label("Memo", 6.4, 28.6, 9.6, 9.6, "#fff", "#3c1c08")
    d["erase"] = group(rubber(("#68b0ff", "#1868a8", "#b0d8ff", "#fff", "#b8c0c8"), "#3c1c08", "#8c5008"), 5.2, 14) + label("Erase", 4.6, 27.8, 9.6, 9.6, "#fff", "#3c1c08")
    d["memo_off"] = pen(("#988050", "#b4a060", "#d0c484", "#d4cc80", "#ece498"), "#484c20", "#988050") + label("Memo", 6.4, 28.6, 9.6, 9.6, "#d8d090", "#484c20")
    d["erase_off"] = group(rubber(("#a0a060", "#988050", "#bcbc78", "#e4dc98", "#b4a868"), "#484c20", "#988050"), 5.2, 14) + label("Erase", 4.6, 27.8, 9.6, 9.6, "#d8d090", "#484c20")
    # (the word and its picture apart, as the game has them: maps show the game's own picture under our word, and French and
    # Spanish have another word)
    for n in ("memo", "erase", "memo_off", "erase_off"):
        at = d[n].rindex("<g>" if "<g>" in d[n] else "<text", 0, d[n].rindex("<text"))
        d[n + "_bare"], d[n] = f'<g transform="translate(0 -4)">{d[n][:at]}</g>', d[n][at:]
    d["eraser"] = group(rubber(("#68b0ff", "#1868a8", "#b0d8ff", "#fff", "#b8c0c8"), INK, "#606870"), .2, .6, .68)
    d["no_memo"] = circle(16, 16, 13, "#fff090") + group(pen(red, INK, "#b0900c"), 2, .8, .8) + circle(16, 16, 11.6, "none", 'stroke="#b80828" stroke-width="3.2"') + line("M8,8L24,24", "#b80828", 3.2)
    blue = "#1870b4"
    d["mark_a"], d["mark_b"], d["mark_c"] = burst(.8, 14, blue, 15), burst(.8, 14, blue, 17), burst(.8, 14, blue, 20.8)
    # (the body lies over the point: open where the point goes on)
    d["mark_a.0"] = burst(.8, 14, blue) + path("M5.5,11.4H10.5V17H5.5Z", "#000", 'data-cut="1"')
    d["say"], d["ask"] = balloon("!", "#a81818"), balloon("?", "#a81818")
    grey = ("#687464", "#30302c", "#a4b8b8")
    d["who"], d["who_two"] = person(32, 4.6, grey, "#401c08"), person(32, 1.6, grey, "#401c08", True)
    d["who_a"], d["who_b"] = (small(person(16, g, grey, "#401c08")) for g in (2.1, .9))
    d["cross"] = line("M4.4,4.4L11.4,11.4M11.4,4.4L4.4,11.4", "#b80828", 2)
    d["blast"] = blast("#f89008", "#ffe010")
    d["picker"] = updown("#a81010", "#a8a8a8", "#b8b8b8")
    for n, c, down in (("up", "#a81010", False), ("down", "#a81010", True), ("up_off", "#bc6850", False), ("down_off", "#bc6850", True)):
        d["floor_" + n] = arrow_sign(c, "#a8a8a8", down)
    for on, n, c in ((False, "fl_", None), (True, "fl_on_", ("#ff9008", "#f80808"))):
        for i in range(1, 14):
            d[f"{n}{i}F.0" if i < 6 else f"{n}B{i}.0"] = storey(str(i), on, c)
        d[n + "1F"], d[n + "B1"] = floor(" F", on, c), floor("B ", on, c)
    c = ("#7c4428", "#1c1414", "#a4b4b0", "#746c60")
    d["ladder_a"], d["ladder_b"] = ladder(True, (c[0], c[3], INK, c[2])), ladder(False, (c[0], INK, c[2], c[2]))
    d["chest"], d["chest_gold"] = chest("#3c6c18", "#d8c010", "#f8e010"), chest("#ff9c10", "#ffe050", "#ffe010")
    d["fire"], d["orb"] = flame("#f03808", "#ff9808", "#ffe820"), orb("#2890e8", "#78c0f8", "#a8e0ff")
    d["back_map"] = back((INK, "#fff", "#94908c", "#b8b8b8"), ("#840c10", "#f80404", "#ff5040"), False)
    d["back_red"] = d["back_red2"] = back(("#603818", "#fff", "#94908c", "#b8b8b8"), ("#840c10", "#f80404", "#ff5040"), False)
    d["back_blue"] = back(("#085098", "#fff", "#60b0a4", "#b8f0d8"), ("#043c98", "#0878f8", "#50a8ff"), False)
    d["back_gold"] = back(("#603818", "#fff", "#b4b4b4", "#b8f0d0"), ("#985008", "#ffa008", "#ffc850"), False)
    d["force_gem"] = inked("M7.8,2L13.8,13H1.8Z", "#d8c820", INK, 1.6) + path("M7.8,2.4L9,11L2.6,12.6Z", "#fff880") + path("M7.8,2.4L13.2,12.6L9,11Z", "#b8a010")
    d["lock"] = inked("M3.6,13.2V5.6C4.4,3.4 6,2.4 7.8,1.2C9.6,2.4 11.2,3.4 12,5.6V13.2Z", "#f0b008", INK, 1.6) + path("M4.4,5.8C5,4.4 6.4,3.4 7.8,2.4C9,3.4 10.4,4.4 11,5.8Z", "#fff490") + circle(7.8, 7.8, 1.5, INK) + path("M7.1,8.4H8.5L9.3,11.8H6.3Z", INK)
    green = "#187c4c"
    d["eye"], d["eye_seen"] = group(eye(green, "#1888f8", "#40e8ff"), 0, .4), group(eye(green, "#f818a0", "#fff820"), 0, .4)
    boat = "M2.2,8C5,4 9,3.6 13,2.8H21.6V13.2H13C9,12.4 5,12 2.2,8Z"
    hull = inked(boat, "#a0a0a0", INK, 1.7) + path("M4,8C6.4,5.4 9.6,4.8 13,4.4H20V11.6H13C9.6,11.2 6.4,10.6 4,8Z", "#8c4808") + path("M4,8C6.4,5.4 9.6,4.8 13,4.4V6H9ZM4,8H12V9.4H8Z", "#c06818") + rect(12.6, 4.4, 1.1, 7.2, "#e08828") + rect(14, 4.6, 5.8, 6.8, "#703404") + rect(15.6, 6.4, 2.4, 3.2, "#381800", .3)
    d["boat_left"], d["boat_right"] = hull, f'<g transform="translate(24 0) scale(-1 1)">{hull}</g>'
    d["boat_up"], d["boat_down"] = f'<g transform="translate(16 0) rotate(90)">{hull}</g>', f'<g transform="translate(0 24) rotate(-90)">{hull}</g>'
    d["boat_small"] = f'<g transform="translate(-.6 2.7) scale(.72)">{hull}</g>'
    wind = "M1.4,2.2C1.6,.6 14.4,.6 14.6,2.2C14.8,4.6 13,5.6 12.4,6.4C12.2,8.6 10.6,9 10,10C9.8,11.6 9,12 8.6,13L7.4,15.2C6.2,14 6.2,12 6.6,10.4C5,9.8 4.6,8 4.8,6.6C2.6,6 1.2,4.4 1.4,2.2Z"
    d["cyclone"] = inked(wind, "#5cacf4", INK, 1.5) + ellipse(8, 2.4, 5.6, .9, "#1c3c84") + line("M2.6,4.4C5,5.8 10,5.6 12.6,4.2M5.4,7.2C7.4,8 9.8,7.8 11.4,6.8M7,10.6C8,10.8 9,10.6 9.6,10", "#e4f4ff", 1.2)
    anchor = lambda rim: line("M8,3V13.4M5.6,6.2H10.4M2.9,9.4C3.6,12 5.6,13.4 8,13.4S12.4,12 13.1,9.4", rim, 4.4) + circle(8, 3, 1.5, "none", f'stroke="{rim}" stroke-width="4.2"') + line("M8,4.8V13.2M5.8,6.2H10.2M3,9.4C3.8,12 5.6,13.2 8,13.2S12.2,12 13,9.4", "#301808", 1.4) + circle(8, 3, 1.4, "none", 'stroke="#301808" stroke-width="1.2"') + path("M2,9.4L4.6,8.4L4.4,11ZM14,9.4L11.4,8.4L11.6,11Z", "#301808")
    d["anchor"], d["anchor_on"] = anchor("#fff"), anchor("#fff010")
    for n, t in (("n", 0), ("s", 180), ("e", 90), ("w", 270)):
        d["way_" + n] = round_arrow(t, (("#90881c", "#dcd468"), "#c01838", "#704008"))
    sky, deep, mid = "#a8dcff", "#1064a4", "#50a0e8"
    big = lambda s, x0, x1, base: text(s, x0, x1, base, 13.4, deep, sky, 3, bold=1)
    tri = lambda t, x, y: f'<g transform="translate({x} {y}) rotate({t})">' + path("M0,-2.4L4.4,2.4H-4.4Z", sky, f'stroke="{sky}" stroke-width="2.6" stroke-linejoin="round"') + path("M0,-1.8L3.6,2.2H-3.6Z", mid) + "</g>"
    d["go_n"], d["go_s"] = tri(0, 8, 3.2) + big("N", 3.6, 12.4, 21.8), big("S", 3.8, 12.2, 12.9) + tri(180, 8, 20.6)
    d["go_e"], d["go_w"] = big("E", 5, 13, 12.9) + tri(90, 20.6, 8), tri(270, 3.4, 8) + big("W", 9.4, 21.8, 12.9)
    boat2 = lambda rim: ("".join(path(p, rim, f'stroke="{rim}" stroke-width="3" stroke-linejoin="round"') for p in ("M1.4,9.4H14.6L12.6,13.8H3.8Z", "M5,8.6C6.4,6.8 7.6,4.4 10.6,2.2C10.2,4.4 11,6.8 10.4,8.6Z")) + inked("M1.4,9.2C5,10 11,10 14.6,9.2L12.8,13.6H3.8Z", "#8c4808", "#301808", 1.2) + line("M3,11.2C6,11.8 10,11.8 13,11.2", "#d07c20", 1)
                        + line("M10.6,1.4V9", "#301808", 1.2) + inked("M4.6,8.4C6.4,6.6 7.4,4 10,2C10,4.4 10.4,6.4 10,8.4Z", "#fff", "#301808", 1) + path("M7,7.6C8.4,6.4 9,4.4 9.4,3.4L9.4,7.6Z", "#c0c0c0"))
    d["ship"], d["ship_on"] = boat2("#fff"), boat2("#fff010")
    d["beedle"], d["beedle_on"] = beedle_ph("#fff"), beedle_ph("#fff010")
    d["spiral"] = line("M8.2,8C7.4,6.6 9.6,6 10.4,7.4C11.4,9.4 8.8,10.8 6.8,9.8C4.2,8.4 4.8,4.6 7.8,3.8C11.4,3 14,6.2 13,9.6C12.2,12 10.4,12.6 8.6,12.8L8,15", "#a8d8ff", 2.6) + line("M8.2,8C7.4,6.6 9.6,6 10.4,7.4C11.4,9.4 8.8,10.8 6.8,9.8C4.2,8.4 4.8,4.6 7.8,3.8C11.4,3 14,6.2 13,9.6C12.2,12 10.4,12.6 8.6,12.8L8,15", "#2888f0", 1.5)
    # the Collection
    for i in range(10):
        d[f"cg{i}"], d[f"cr{i}"] = digit(i, "#18f808", "#084c08", 12.1, 11), digit(i, "#f05858", "#880808", 12.1, 11)
    gold = ("#a06800", "#c08c20", "#a46c00")
    d["fr_wide"], d["fr"], d["fr_ship"] = frame(96, 40, gold), frame(40, 40, gold), frame(50, 40, gold)
    d["fr_open"] = frame(32, 32, ("#7c5000", "#c08c20", "#a46c00"), True)
    d["corner_white"], d["corner"] = corners(32, 30, "#fff"), corners(32, 30, "#ff9c10")
    d["tab_dim"], d["tab_on"], d["tab_other"] = pill(("#208484", "#849898")), pill(("#40c0c0", "#ccf0f0"), True), pill(("#8c600c", "#c09850"))
    olive = "#584818"
    d["next"], d["prev"], d["next_b"], d["prev_b"] = chevron(6, "#fff", olive, False), chevron(4.6, "#fff", olive, True), chevron(4, "#fff", olive, False), chevron(6.4, "#fff", olive, True)
    d["next_on"], d["prev_on"] = chevron(6, "#ffc008", olive, False), chevron(4.6, "#ffc008", olive, True)
    shop, shop_off = ("#9c6210", "#c57b18", "#e69431", "#642400", "#fff"), ("#c5a46a", "#deac73", "#eebd83", "#a47b62", "#fff")
    bag, bag_off = ("#390852", "#624173", "#9473ac", "#390852", "#fff"), ("#8b739c", "#a494ac", "#c5accd", "#8b739c", "#fff")
    for w, x0, x1 in (("Quit", 21.4, 58.6), ("Buy", 25, 55)):
        d["shop_" + w], d["shop_off_" + w] = banner(w, x0, x1, shop), banner(w, x0, x1, shop_off)
    # (Spanish has the right end of some in its own colours)
    d["shop_es"], d["shop_off_es"] = banner("Quit", 21.4, 58.6, ("#ac6200", "#d57b08", "#f69c18", "#7b2900", "#fff")), banner("Quit", 21.4, 58.6, ("#cda46a", "#e6ac73", "#ffc57b", "#b4836a", "#fff"))
    d["bag_es"], d["bag_off_es"] = banner("Quit", 21.4, 58.6, ("#41085a", "#7b4a7b", "#a473ac", "#41085a", "#fff"), 15, 22.2), banner("Quit", 21.4, 58.6, ("#9473a4", "#b494b4", "#cdaccd", "#9473a4", "#fff"), 15, 22.2)
    for w, x0, x1 in (("Explanation", 6.4, 73.6), ("Sell", 25, 54), ("Quit", 21.4, 58.6), ("Stow", 20, 60), ("Attach", 11, 69)):
        k = 13 if w == "Explanation" else 15
        d["bag_" + w], d["bag_off_" + w] = banner(w, x0, x1, bag, k, 22.2), banner(w, x0, x1, bag_off, k, 22.2)
    return d


def st(it):
    d = {}
    face, driver = link(), link(cap=True)
    d["link"], d["link_cap"] = face, driver
    bare = link(cap=None)
    d["link_pin"], d["link_pin_up"] = pin(group(face, 2.6, .2, .68)), pin(group(face, 2.6, 3.9, .68), "up")
    d["cap_pin"], d["cap_pin_up"] = pin(group(bare, 2.6, .2, .68)), pin(group(bare, 2.6, 3.2, .68), "up")
    d["link_there"], d["cap_there"], d["cap_there.0"] = pointing(group(face, 4, 1.9, .7), "#ff5050"), pointing(group(bare, 4.6, 1.2, .68), "#ff5050"), group(CAP, 2.6, .2, .68)
    d["zelda"], d["engineer"], d["beedle"] = zelda(), engineer(), beedle()
    d["skull"], d["skull_pirate"] = skull(), skull(PIRATE)
    d["sad"], d["sad_b"] = sad(False), sad(True)
    d["old_engine"], d["old_engine_up"] = old_engine(False), old_engine(True)
    violet = ("#7850ff", "#3408b0", "#a898ff", "#fff", "#b8b8c0")
    red = ("#a82808", "#d04414", "#ff9070", "#f8d010", "#fff8a0")
    pale = ("#a08c5c", "#b8a870", "#dcd0a0", "#ece0b0", "#fffce0")
    d["memo"] = pen(red, INK, "#605048")
    d["memo_off"] = pen(pale, INK, "#605048")
    d["erase"] = group(rubber(violet, INK, "#605048"), 4.8, 13.4)
    d["erase_off"] = group(rubber(("#ccb880", "#b0a068", "#e0d4a4", "#ece0b0", "#c4b480"), INK, "#605048"), 4.8, 13.4)
    d["memo.0"], d["erase.0"] = label("Memo", 5, 29.4, 11.6, 10, "#fff", "#101010"), label("Erase", 3.4, 29.4, 11.6, 10, "#fff", "#101010")
    d["eraser"] = group(rubber(violet, INK, "#605048"), .4, 1.2, .67)
    d["no_memo"] = "".join(group(pen(pale, i, i), *at) for i, at in (("#fff", (-2.4, -8.4, .98)), ("#705840", (-1.6, -7.4, .92)))) + line("M4,3.4L19.6,20", "#fff", 5) + line("M4,3.4L19.6,20", "#ff6c08", 3)
    d["picker"] = updown("#ac2000", "#ccbc84", "#9c8c5c")
    for n, c, down in (("up", "#ac2000", False), ("down", "#ac2000", True), ("up_off", "#9c8c5c", False), ("down_off", "#9c8c5c", True)):
        d["floor_" + n] = arrow_sign(c, "#ccbc84", down)
    for on, n, c in ((False, "fl_", None), (True, "fl_on_", ("#ffbc08", "#c81810"))):
        for i in range(1, 31):
            d[f"{n}{i}.0"] = storey(str(i), on, c)
        d[n + "1"], d[n + "B1"], d[n + "1F"] = floor("", on, c), floor("B ", on, c), floor(" F", on, c)
    d["back"] = back((INK, "#f8f0c8", "#ccb880", "#9c8c5c"), ("#6c1400", "#f06400", "#b03408"))
    d["back_on"] = back(("#505854", "#fff", "#ccb880", "#b0a068"), ("#c84808", "#ffc008", "#f07008"))
    d["back_m"], d["back_m_on"] = d["back"], back(("#5c3800", "#fff", "#ccb880", "#b0a068"), ("#c86000", "#ffd800", "#d04c08"))
    purple = "#3408b0"
    d["mark_0"], d["mark_1"], d["mark_2"] = burst(2.4, 13.6, purple), group(burst(1, 15, None, 18.4), .6, 1.3, .94), group(burst(1, 15, None, 18.4), .6, .3, .94)
    d["mark_1.0"], d["mark_1.1"] = path("M2.6,1.3H6.4L5.4,6.8H3.6Z", purple, f'stroke="{purple}" stroke-width=".6" stroke-linejoin="round"'), ellipse(4.5, 3.4, 1.4, 1.2, purple)
    d["mark_1.2"], d["mark_3.2"] = group(d["mark_1"], -4, -12), group(burst(1, 15, None, 20.4), -3.4, -12.2, .94)
    d["mark_4.0"] = path("M2,2.2H7L6,5.8H3Z", purple, f'stroke="{purple}" stroke-width=".6" stroke-linejoin="round"')
    d["say"], d["say.0"], d["ask.0"] = balloon("", ""), group(sign("!", "#c84410"), -4), group(sign("?", "#c84410"), -1)
    boned = skull(horned(), ("#d8e0d8", "#b0bcb4"))
    d["skull_say.0"], d["skull_head_1.0"] = group(boned, 2.6, 1.5, .68), group(boned, 2.6, 1.5, .68) + path("M5.2,11.2H10.8V13.4H5.2Z", INK, f'stroke="{INK}" stroke-width=".8"') + path("M5.8,12H10.2V13.2H5.8Z", "#d8e0d8") + line("M7.2,12V13.2M8.8,12V13.2", INK, .5)
    d["skull_head_0"] = head("")
    grey = ("#4c4c58", "#181818", "#7c8898")
    d["who"], d["who_two"] = group(person(32, 4.6, grey, INK), -.5), group(person(32, 1.6, grey, INK, True), -.5)
    d["who_a"], d["who_b"] = (small(person(16, g, grey, INK)) for g in (2.1, 1))
    d["blast"] = blast("#ffc008", "#ffe010")
    d["ladder_a"], d["ladder_b"] = ladder(True, ("#702c00", "#646470", INK, "#50505c")), ladder(False, ("#702c00", INK, "#646470", "#50505c"))
    d["chest"], d["chest_gold"] = chest("#046404", "#f8f020", "#ffc808"), chest("#ffc008", "#ffe878", "#ffe000")
    d["fire"], d["fire_blue"], d["orb"] = flame("#b82800", "#ff7808", "#ffd010"), flame("#6838f8", "#9878ff", "#d0c0ff"), orb("#6030f0", "#8c60ff", "#c4b4ff")
    d["key"], d["key_white"] = key(7.6, False), key(7.6, True)
    d["tear"], d["tear_off"] = tear("#ff9808", "#ffc408", "#fff080"), tear("#94702c", "#705428", "#705428")
    d["tear_small"] = group(tear("#ff9808", "#ffc408", "#fff080"), 1.4, 1.6, .8)
    green = "#187c4c"
    d["eye"], d["eye_a"], d["eye_b"], d["eye_c"] = eye(green, "#0860f8", "#10d8ff"), eye(green, "#ff4070", "#fff010"), eye(green, "#ff4070", "#fff010", .9), eye(green, "#ff4070", "#fff010", 1.6)
    kinds = (("a", "up", ("#4c7c48", "#74a068", "#c0f0c0")), ("b", "side", ("#c02434", "#f05060", "#ffb0b0")), ("c", "down", ("#0c84a8", "#40b0b4", "#f8ffd8")))
    for n, h, c in kinds:
        d["phantom_" + n], d["phantom_seen_" + n] = phantom(c, h), phantom(("#985468", "#c49cac", "#f0e0e0"), h, True)
    d["fire_skull"], d["fire_skull_red"] = fire_skull("#3408b0", "#7c50ff", "#c0a8ff"), fire_skull("#641400", "#f06400", "#ffc008")
    d["padlock"] = padlock()
    for n, c in (("a", ("#3c7450", "#5ca478", "#90d8a8")), ("b", ("#6c50b8", "#a080f0", "#d0b8ff")), ("c", ("#9c7c20", "#d0a838", "#f8e080")), ("d", ("#8c3420", "#c05c40", "#f09c78"))):
        d["gate_" + n] = gate(c)
    for n, c in (("a", "#306018"), ("b", "#9cdcf8"), ("c", "#085088"), ("d", "#b89c5c")):
        d["cave_" + n] = ellipse(8, 7.5, 7.8, 5.4, c)
    d["cave_a.0"] = cave()
    d["hole"] = circle(8, 8, 5, "#6030f0") + circle(8, 8, 3.9, "#3408b0") + circle(8, 8, 3.1, "#181420")
    for i in range(4):
        d[f"train_side_{i}"], d[f"train_up_{i}"] = engine_side(i * .9 if i else 0, LAMPS[i]), engine_up(i * .7, LAMPS[i])
    for n, t in (("n", 0), ("s", 180), ("e", 90), ("w", 270)):
        d["way_" + n] = round_arrow(t, (("#a86c08", "#e0a020"), "#38bc08", "#703c08"))
    k = 4 / 3
    d["big_leaf"], d["big_boomerang"], d["big_bow"], d["big_wand"] = grow(it["it_leaf"], k), grow(it["it_boomerang"], k), grow(it["it_bow2"], k), grow(it["it_wand"], k)
    d["big_bomb"], d["big_bow_light"] = grow(it["it_bomb"], k), grow(it["it_bow"], k)
    d["flute"] = flute()
    for i, (c, sp) in enumerate(((("#8c5c08", "#c88c10", "#ffd410"), "#744808"), (("#b03c08", "#f06808", "#ff9018"), "#a03004"), (("#4c8c7c", "#90d0a8", "#d8ffa8"), "#205c74"), (("#3c8808", "#78c010", "#c0f818"), "#306c08"), (("#5c48a0", "#a894e0", "#a878d0"), "#5838a0"))):
        d[f"note_{i}"] = note(c, sp)
    d["letter"] = letter()
    for n, c in (("a", "#086850"), ("b", "#009878"), ("c", "#08c098")):
        d["letter_on_" + n] = path(EDGE, "none", f'stroke="{c}" stroke-width="2.6" stroke-linejoin="round"')
    return d
