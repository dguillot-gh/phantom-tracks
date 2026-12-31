"""Spirit Tracks: the "x" before how much the train carries (the wagon and what lies on it stay the game's own sharp pixels)."""
from drawings import line


def st():
    d = {}
    # (the strokes and the outline as wide as those of the digits it stands beside)
    x = "M2.15,2.15L4.95,4.95M4.95,2.15L2.15,4.95"
    d["cargo_times"] = line(x, "#282828", 4.1) + line(x, "#fff", 1.9)
    return d
