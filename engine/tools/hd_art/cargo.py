"""Spirit Tracks: the "x" before how much the train carries."""
from drawings import line


def st():
    # (the strokes and the outline as wide as those of the digits it stands beside)
    x = "M2.15,2.15L4.95,4.95M4.95,2.15L2.15,4.95"
    return {"cargo_times": line(x, "#282828", 4.1) + line(x, "#fff", 1.9)}
