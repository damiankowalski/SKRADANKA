"""Candles that burn, to look at closely: the three on their dish of families/candle.py (the same heights, so a flame's
place is the same), their wax glowing below the flames and run down their sides. The flames and the light are the scene's
(Tools/BuildDemoProject.py, crypt_light); the glow is the picture's only, guards see no light in it."""

import math

from families.candle import SEGMENTS, dish
from propgen import shape

FAMILY = "burning"
BUDGET = "furniture"  # three candles in the hand's reach of the camera
KIT = ("shape.py", "../families/candle.py")
VARIANTS = {"cluster": {}}


def glow(prop, first, top, height):
    """Lays the parts from `first` on along the glow's picture: its top at the flame, its foot at the candle's."""
    for part in prop.parts[first:]:
        if part.material == "wax_lit":
            for face in part.faces:
                face.uvs = [(0.5, 0.01 + 0.98 * min(1.0, max(0.0, (top - p[1]) / height))) for p in face.points]


def candle(prop, x, z, base, height, radius, lod, sides):
    """As tall as families/candle.py's, its wax run down its side into a pool."""
    lods, top, first = (lod,), base + height, len(prop.parts)
    reach = max(height, 0.11)  # the light gets as far down a short candle as down a tall one
    if lod == 2:
        for low, high in ((0.0, 0.6), (0.6, 1.0)):
            prop.box((x, base + height * (low + high) / 2, z), (radius * 1.8, height * (high - low), radius * 1.8), "wax_lit", lods=lods, name="candle")
        glow(prop, first, top, reach)
        return
    prop.lathe([(radius * 1.05, base), (radius * 1.01, base + height * 0.5), (radius * 0.99, top - height * 0.12), (radius * 0.95, top)], sides,
               "wax_lit", lods=lods, name="candle", centre=(x, 0, z), smooth=True)
    prop.lathe([(radius * 0.95, top), (radius * 0.55, top - 0.006)], sides, "wax_lit", caps=(False, True), lods=lods, name="top",
               centre=(x, 0, z))
    if lod == 0:
        prop.box((x, top + 0.003, z), (0.002, 0.014, 0.002), "iron", lods=lods, name="wick")
        for n in range(4):  # runs of wax, and the pool they end in
            a = n * 1.7 + x * 40
            long = height * (0.35 + 0.2 * ((n * 7) % 3))
            dx, dz = math.cos(a) * radius * 0.98, math.sin(a) * radius * 0.98
            shape.rod(prop, [(x + dx, top - 0.002, z + dz), (x + dx * 1.04, top - long * 0.5, z + dz * 1.04), (x + dx * 1.07, top - long, z + dz * 1.07)],
                      [0.0025, 0.0032, 0.0045], 5, "wax_lit", lods, "run")
        prop.lathe([(radius * 1.7, base), (radius * 1.5, base + 0.004), (radius * 1.02, base + 0.008)], sides, "wax_lit",
                   caps=(False, False), lods=lods, name="pool", centre=(x, 0, z), smooth=True)
    glow(prop, first, top, reach)


def build(prop):
    for lod, sides in enumerate(SEGMENTS):
        dish(prop, 0.11, lod, sides)
        for (x, z), height in zip(((-0.035, 0.02), (0.04, 0.025), (0.0, -0.04)), (0.2, 0.13, 0.08)):
            candle(prop, x, z, 0.006, height, 0.018, lod, sides)
