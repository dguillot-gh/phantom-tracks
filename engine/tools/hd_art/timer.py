"""The temple's timer in Phantom Hourglass: the four hourglasses, the digits and the colon, dark and red."""
from drawings import circle, line, path

# colours: letter, white round it, the pale edge outside
DARK = ("#183931", "#f6f6f6", "#c5e6e6")
RED = ("#cd0800", "#fff", "#ffe6de")

# (each in its 16 x 16 sprite; holes with the even-odd rule)
DIGITS = [
    "M7.5,2C10.5,2 12.05,4.6 12.05,8S10.5,14 7.5,14S3.1,11.4 3.1,8S4.6,2 7.5,2ZM7.55,3.6C6.4,3.6 5.75,5.2 5.75,8S6.4,12.4 7.55,12.4S9.4,10.8 9.4,8S8.7,3.6 7.55,3.6Z",
    "M8.4,2.1H10V13C10,13.6 9.5,14 8.7,14H7.3V4.9H5.1V3.6C6.6,3.5 7.6,3 8.4,2.1Z",
    "M4.1,4.9C4.2,3.1 5.6,2 7.6,2C9.7,2 11,3.3 11,5.1C11,7.4 9,9.2 6.9,11.4H9.5C10.1,11.4 10.6,11.2 11,10.9V13.9H4V12C6.6,9.4 8.4,7.4 8.4,5.4C8.4,4.4 7.7,3.8 6.8,3.8C5.7,3.8 4.9,4.3 4.1,4.9Z",
    "M4.1,4.3C4.6,2.8 5.9,2 7.6,2C9.6,2 11,3.1 11,4.8C11,6.1 10.3,7 9.3,7.6C11,8.1 12,9.2 12,10.7C12,12.8 9.9,14 7.2,14C5.9,14 4.7,13.8 4,13.4L4.3,12.3C5.1,12.5 5.9,12.6 6.6,12.6C8.3,12.6 9.2,11.8 9.2,10.6C9.2,9.2 8,8.5 6,8.5V7.2C7.6,7 8.4,6.2 8.4,5.1C8.4,4.2 7.7,3.6 6.8,3.6C5.8,3.6 5,4 4.1,4.3Z",
    "M7.7,2H10.1V9.9H12V11.9H10.1V14H8V11.9H3V10.3ZM8,5.6L5.4,9.9H8Z",
    "M5,2.2H11L10.5,4.1H7V7.2C10,7.2 12,8.4 12,10.5C12,12.8 9.8,14 6.9,14C6.2,14 5.5,14 4.9,13.8L5.2,12.6C5.8,12.7 6.2,12.7 6.7,12.7C8.3,12.7 9.2,11.9 9.2,10.7C9.2,9.3 7.6,8.4 4.2,8.1Z",
    "M9.6,2C8,3.8 7,5.4 6.2,7.3C6.9,6.9 7.5,6.8 8.2,6.8C10.5,6.8 12,8.2 12,10.3C12,12.5 10.3,14 7.5,14C4.7,14 3.1,12.4 3.1,9.9C3.1,6.9 5.3,4 8.1,2ZM7.3,8.1C6.3,8.1 5.7,9 5.7,10.3C5.7,11.7 6.4,12.7 7.6,12.7C8.7,12.7 9.3,11.8 9.3,10.4C9.3,9 8.5,8.1 7.3,8.1Z",
    "M4,2.2H11V4.2C9.6,7.2 8.7,10.4 8.1,14H6C6.4,10.6 7.4,7.3 8.7,4.6H5.5C4.9,4.6 4.4,4.8 4,5.2Z",
    "M7.6,2C9.9,2 11.4,3.1 11.4,4.9C11.4,6 10.7,6.9 9.6,7.5C11.1,8.1 12,9.2 12,10.6C12,12.7 10.2,14 7.6,14S3.1,12.7 3.1,10.7C3.1,9.3 4,8.2 5.4,7.6C4.4,7 3.8,6.1 3.8,5.1C3.8,3.2 5.3,2 7.6,2ZM7.6,3.3C6.6,3.3 6,4 6,4.9S6.8,6.4 8.2,7C8.9,6.5 9.3,5.8 9.3,5C9.3,3.9 8.6,3.3 7.6,3.3ZM6.8,8.4C6.1,8.9 5.7,9.6 5.7,10.5C5.7,11.8 6.5,12.7 7.6,12.7S9.5,11.9 9.5,10.9C9.5,9.7 8.5,9 6.8,8.4Z",
    "M5.6,14C7.2,12.2 8.2,10.6 9,8.7C8.3,9.1 7.7,9.2 7,9.2C4.6,9.2 3.1,7.8 3.1,5.8C3.1,3.5 4.8,2 7.6,2C10.4,2 12,3.5 12,6C12,9.1 9.8,12 7.1,14ZM7.8,7.9C8.8,7.9 9.4,7 9.4,5.8C9.4,4.3 8.7,3.3 7.5,3.3C6.4,3.3 5.8,4.2 5.8,5.6C5.8,7 6.6,7.9 7.8,7.9Z",
]


def letter(d, c):
    ink, white, pale = c
    a = 'fill-rule="evenodd" stroke-linejoin="round"'
    return (path(d, pale, f'{a} stroke="{pale}" stroke-width="3.9"') + path(d.split("Z")[0] + "Z", white, f'{a} stroke="{white}" stroke-width="3"')
            + path(d, ink, a))


def colon(c):
    ink, white, pale = c
    back = "".join(line("M3.95,5.8V10.8", f, w) for f, w in ((pale, 5.7), (white, 5)))
    return back + circle(3.95, 5.7, 1.3, ink) + circle(3.95, 10.9, 1.3, ink)


INK, TOP = "#183931", "#c5e6e6"
# The glass: a heart above, the same turned over below, and the neck between them
UPPER = "M16.5,8.3C15.7,6.5 11,5.9 10.6,8.9C10.3,11.6 13.6,13.2 14.8,15.8V16H18.2V15.8C19.4,13.2 22.7,11.6 22.4,8.9C22,5.9 17.3,6.5 16.5,8.3Z"
LOWER = "M16.5,23.7C15.7,25.5 11,26.1 10.6,23.1C10.3,20.4 13.6,18.8 14.8,16.2V16H18.2V16.2C19.4,18.8 22.7,20.4 22.4,23.1C22,26.1 17.3,25.5 16.5,23.7Z"
BODY = "M10,.9H23V4.6L22.6,5.4L23.4,6.6L22.9,10C22.3,12.2 19,13.6 18.8,16C19,18.4 22.3,19.8 22.9,22L23.4,25.4L22.6,26.6L23,27.4V31.1H10V27.4L10.4,26.6L9.6,25.4L10.1,22C10.7,19.8 14,18.4 14.2,16C14,13.6 10.7,12.2 10.1,10L9.6,6.6L10.4,5.4L10,4.6Z"
# one of the four horns: from the middle over the glass, out and down, its end curled up
HORN = "M16.5,6.9C15.4,5.3 12.6,4.8 11,6.5C10.1,7.5 9.6,8.6 8.1,8.6C6.3,8.6 5.9,6.2 7.4,5.8C8.6,5.5 9,6.9 8,7.1"

FLIP = 'transform="matrix(1 0 0 -1 0 32)"'
SIDE = 'transform="matrix(-1 0 0 1 33 0)"'


def group(s, how):
    return f"<g {how}>{s}</g>"


def four(s):
    top = s + group(s, SIDE)
    return top + group(top, FLIP)


def frame():
    """The upper cap and the metal under it; the lower one is the same, turned over (its light still from above)."""
    s = path("M10.6,4.6H22.4L22.2,6.6C20.6,5.6 17.4,6 16.5,8C15.6,6 12.4,5.6 10.8,6.6Z", "#94b4c5")
    s += path("M14.4,5H19.4L18,6.1C17.3,6.3 16.8,7 16.5,7.8C16.2,7 15.6,6.4 14.8,6.1Z", TOP) + path("M15.6,5.2H17L16.5,7Z", "#fff")
    return s + path("M10.6,3.9H22.4V4.8H10.6Z", "#416a68")


def cap(y):
    s = path(f"M10.5,{y}h12v2.7h-12z", "#94b4c5", f'stroke="{INK}" stroke-width="1" stroke-linejoin="round"')
    return (s + path(f"M11,{y + .4}h11v1.1h-11z", TOP) + path(f"M18,{y + .4}h2v1.1h-2z", "#94b4c5") + path(f"M18,{y + 1.5}h2v.9h-2z", "#628b9c")
            + path(f"M11,{y + 1.5}h1v.9h-1zM21,{y + 1.5}h1v.9h-1z", "#628b9c") + path(f"M12,{y + .4}h1.1v2h-1.1z", "#fff"))


def hourglass(n):
    """n: how far the sand has run, 0 (all above) to 3 (all below)."""
    white = 'stroke="#f6f6f6" stroke-width="1.9" stroke-linejoin="round"'
    s = path(BODY, "#f6f6f6", white) + path("M10.6,11.2C12.6,13.4 12.6,18.6 10.6,20.8H22.4C20.4,18.6 20.4,13.4 22.4,11.2Z", "#f6f6f6") + four(line(HORN, "#f6f6f6", 4.2))
    s += path(BODY, INK)
    s += frame() + group(frame(), FLIP) + cap(1.5) + cap(27.8)
    clip = f'<clipPath id="up-ID"><path d="{UPPER}"/></clipPath><clipPath id="low-ID"><path d="{LOWER}"/></clipPath>'
    glass = 'fill="url(#glass-ID)"'
    s += clip + ('<linearGradient id="glass-ID" x1="0" x2="1" y1="0" y2="0"><stop offset="0" stop-color="#52a47b"/><stop offset=".3" stop-color="#8bc5ac"/>'
                 '<stop offset=".75" stop-color="#8bc5ac"/><stop offset="1" stop-color="#52a47b"/></linearGradient>'
                 '<linearGradient id="sand-ID" x1="0" x2="1" y1="0" y2="0"><stop offset="0" stop-color="#d5ac18"/><stop offset=".3" stop-color="#ebd93c"/>'
                 '<stop offset=".7" stop-color="#decd31"/><stop offset="1" stop-color="#c49a18"/></linearGradient>')
    rim = "#83832a"
    for d, clip_, top in ((UPPER, "up", (7, 9.5, 11.6, 99)[n]), (LOWER, "low", (99, 23, 20.2, 15)[n])):
        full = top in (7, 15)
        inside = f'<path d="{d}" {glass}/>'
        if top < 40:
            inside += f'<rect x="9" y="{top}" width="15" height="20" fill="url(#sand-ID)"/>' if not full else f'<path d="{d}" fill="url(#sand-ID)"/>'
            if not full:
                inside += f'<rect x="9" y="{top - .1}" width="15" height=".95" fill="{rim}"/>'
        if clip_ == "low" and n in (1, 2):
            inside += f'<rect x="15.95" y="15" width="1.1" height="{top - 15}" fill="#d5ac18"/>'
        s += f'<g clip-path="url(#{clip_}-ID)">{inside}</g>'
        # (the edge, dark; olive where the sand touches it)
        s += path(d, "none", f'stroke="{INK}" stroke-width=".7" stroke-linejoin="round"')
    if n == 0:
        s += path(UPPER, "none", f'stroke="{rim}" stroke-width=".55" transform="translate(16.5 11.6) scale(.92) translate(-16.5 -11.6)"')
    if n == 3:
        s += path(LOWER, "none", f'stroke="{rim}" stroke-width=".55" transform="translate(16.5 20.4) scale(.92) translate(-16.5 -20.4)"')
    s += path("M15.05,15.3H17.95V16.7H15.05Z", rim) + (path("M15.95,15.3H17.05V17H15.95Z", "#d5ac18") if n in (1, 2) else "")
    s += four(line(HORN, INK, 2.5))
    s += four(line(HORN, "#94b4c5", 1.15) + line("M15.9,6.2C14.8,5.4 13,5.3 11.9,6.2M7,7.9C6.4,7.2 6.7,6.3 7.5,6.2", TOP, .5))
    # shine
    s += line("M13.5,9.2V10.4", "#fff", 1.1) + line("M20.3,9.6L19.7,10.8", "#eeff6a" if n == 0 else TOP, .8)
    s += line("M13.6,21.8L14.3,20.4", "#fff", 1.1) + line("M19.6,20.4L20,21.2", "#eeff6a" if n == 3 else TOP, .8)
    return s


def ph():
    out = {f"tm_glass{i}": hourglass(i) for i in range(4)}
    for i, d in enumerate(DIGITS):
        out[f"tm{i}"], out[f"tl{i}"] = letter(d, DARK), letter(d, RED)
    return out | {"tm_colon": colon(DARK), "tl_colon": colon(RED)}
