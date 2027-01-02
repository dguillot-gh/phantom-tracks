#!/usr/bin/env python3
"""Packs waifu2x's upconv_7 2x model for the launcher (engine/frontend/src/launcher_art.cpp) and prints the numbers
engine/tests/test_launcher_art.cpp compares with.

  python make_waifu2x_weights.py <scale2.0x_model.json> [engine/frontend/res/waifu2x/upconv_7_scale2x.f16]

The model is waifu2x's upconv_7 scale2.0x_model.json (https://github.com/nagadomi/waifu2x, MIT). The file is every
layer's weights then its biases as little-endian 16 bit floats; the last layer's weights are [in][out][4][4].
"""
import json
import sys

import numpy as np


def layers(path):
    return [(np.array(l["weight"], np.float32), np.array(l["bias"], np.float32)) for l in json.load(open(path))]


def up(net, rgb):  # rgb: HxWx3 uint8 -> 2Hx2Wx3 uint8
    x = np.pad(rgb.astype(np.float32).transpose(2, 0, 1) / 255, ((0, 0), (7, 7), (7, 7)), "edge")
    for w, b in net[:-1]:
        c, h, n = x.shape
        o = np.zeros((w.shape[0], (h - 2) * (n - 2)), np.float32)
        for i in range(3):
            for j in range(3):
                o += w[:, :, i, j] @ x[:, i:h - 2 + i, j:n - 2 + j].reshape(c, -1)
        o += b[:, None]
        x = np.where(o > 0, o, o * .1).reshape(-1, h - 2, n - 2)
    w, b = net[-1]
    c, h, n = x.shape
    o = np.zeros((3, 2 * h + 2, 2 * n + 2), np.float32)
    for i in range(4):
        for j in range(4):
            o[:, i:i + 2 * h:2, j:j + 2 * n:2] += (w[:, :, i, j].T @ x.reshape(c, -1)).reshape(3, h, n)
    o = o[:, 3:-3, 3:-3] + b[:, None, None]
    return (o.clip(0, 1) * 255 + .5).astype(np.uint8).transpose(1, 2, 0)


def made_up(w=75, h=41):  # the test's picture: shapes of its own, wider than one tile
    y, x = np.mgrid[0:h, 0:w]
    r = (x * 7 + y * 3) % 256
    g = np.where((x - 30) ** 2 + (y - 20) ** 2 < 150, 220, 40)
    b = np.where((x // 6 + y // 5) % 2 == 0, 200, 90)
    return np.stack([r, g, b], 2).astype(np.uint8)


if __name__ == "__main__":
    net = layers(sys.argv[1])
    half = [(w.astype("<f2").astype(np.float32), b.astype("<f2").astype(np.float32)) for w, b in net]
    if len(sys.argv) > 2:
        with open(sys.argv[2], "wb") as f:
            for w, b in net:
                f.write(w.astype("<f2").tobytes())
                f.write(b.astype("<f2").tobytes())
    full, packed = up(net, made_up()), up(half, made_up())
    print("numbers", sum(w.size + b.size for w, b in net), "largest difference from half floats", int(np.abs(full.astype(int) - packed).max()))
    for x, y in ((0, 0), (149, 81), (60, 40), (127, 50), (128, 50), (37, 11), (83, 63), (100, 5), (14, 80), (149, 0)):
        print("        {%d, %d, {%d, %d, %d}}," % (x, y, *full[y, x]))
