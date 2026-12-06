"""Candles off their candlesticks: a burnt-down stub in a pool of its own wax, three candles of different heights on a
pewter dish, and a chamberstick (a dish with a ring to carry it by) for the bedroom and the servants' stairs. The
light itself is the scene's (Tools/BuildDemoProject.py lamp); these are the wax and the pewter."""

import math

FAMILY = "candle"
BUDGET = "clutter"
VARIANTS = {
    "stub": {"kind": "stub"},
    "cluster": {"kind": "cluster"},
    "chamberstick": {"kind": "chamberstick"},
}

SEGMENTS = (12, 8, 6)


def candle(prop, x, z, base, height, radius, lod, sides):
    lods = (lod,)
    top = base + height
    if lod == 2:
        prop.box((x, base + height / 2, z), (radius * 1.8, height, radius * 1.8), "wax", lods=lods, name="candle")
        return
    # The top melts into a shallow cup with a dark wick (a thin box).
    prop.lathe([(radius, base), (radius * 0.97, top)], sides, "wax", lods=lods, name="candle", centre=(x, 0, z),
               smooth=lod < 2)
    prop.lathe([(radius * 0.97, top), (radius * 0.6, top - 0.004)], sides, "wax", caps=(False, True), lods=lods, name="top",
               centre=(x, 0, z))
    if lod == 0:
        prop.box((x, top + 0.004, z), (0.002, 0.012, 0.002), "iron", lods=lods, name="wick")


def dish(prop, radius, lod, sides):
    if lod == 2:
        prop.lathe([(radius * 0.8, 0.0), (radius, 0.012)], sides, "pewter", caps=(True, True), lods=(lod,), name="dish")
        return
    prop.lathe([(radius * 0.8, 0.0), (radius, 0.012), (radius * 0.96, 0.014)], sides, "pewter", caps=(True, False),
               lods=(lod,), name="dish", smooth=lod < 2)
    prop.lathe([(radius * 0.96, 0.014), (radius * 0.85, 0.006)], sides, "pewter", caps=(False, True), lods=(lod,),
               name="dish_top")


def build(prop, kind):
    for lod, sides in enumerate(SEGMENTS):
        if kind == "stub":
            prop.lathe([(0.04, 0.0), (0.036, 0.004), (0.022, 0.008)], sides, "wax", caps=(True, True), lods=(lod,),
                       name="pool", smooth=lod < 2)
            candle(prop, 0, 0, 0.004, 0.05, 0.02, lod, sides)
        elif kind == "cluster":
            dish(prop, 0.11, lod, sides)
            for (x, z), height in zip(((-0.035, 0.02), (0.04, 0.025), (0.0, -0.04)), (0.2, 0.13, 0.08)):
                candle(prop, x, z, 0.006, height, 0.018, lod, sides)
        else:
            dish(prop, 0.08, lod, sides)
            prop.lathe([(0.022, 0.006), (0.018, 0.04)], sides if lod < 2 else 4, "pewter", caps=(False, True), lods=(lod,),
                       name="socket",
                       smooth=lod < 2)
            candle(prop, 0, 0, 0.04, 0.12, 0.014, lod, sides)
            if lod == 0:
                # The finger ring at the dish's edge: an arc of short bars, upright.
                points = [(0.08 + 0.025 * math.sin(math.pi * n / 6), 0.012 + 0.03 * (1 - math.cos(math.pi * n / 6)) / 2)
                          for n in range(7)]
                for (x0, y0), (x1, y1) in zip(points, points[1:]):
                    length = math.hypot(x1 - x0, y1 - y0)
                    prop.box(((x0 + x1) / 2, (y0 + y1) / 2, 0), (length + 0.003, 0.005, 0.008), "pewter",
                             rotate=(0, 0, math.degrees(math.atan2(y1 - y0, x1 - x0))), lods=(lod,), name="ring")
