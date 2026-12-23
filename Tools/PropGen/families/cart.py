"""A handcart: a plank tray on two spoked wheels, two shafts to push it by at its back (+Z), legs under them for when it
stands. "leftovers" is heaped with what is left of a feast under a sacking cover: the mission's way out."""

import math

FAMILY = "cart"
BUDGET = "big"
VARIANTS = {
    "leftovers": {"width": 0.96, "length": 1.9, "floor": 0.5, "sides": 0.42, "wheel": 0.42},
}

THICK = 0.025
SHAFT = 0.05          # the shafts' thickness
SHAFT_HEIGHT = 1.03   # where the hands of whoever pushes it take them (the Walk_Carry clip's)
SHAFT_APART = 0.225   # each this far from the middle
SHAFT_REACH = 0.62    # how far they stand out behind the tray
SPOKES = 8


def add_wheel(prop, x, radius):
    """A spoked wheel at the tray's side, its axle along X: iron tyre, wooden rim, spokes, a hub."""
    centre, lie = (x, radius, 0.0), (0, 0, 90)
    half = 0.028
    for material, outer, inner, lods, segments in (("iron", radius, radius - 0.012, (0,), 20), ("wood_dark", radius - 0.012, radius - 0.07, (0,), 20),
                                                   ("wood_dark", radius, radius - 0.075, (1,), 12)):
        prop.lathe([(inner, -half), (outer, -half), (outer, half), (inner, half)], segments, material, centre=centre, rotate=lie,
                   lods=lods, name="rim")
        prop.lathe([(inner, -half), (inner, half)], segments, material, centre=centre, rotate=lie, lods=lods, name="rim inside",
                   inside=True)
    prop.lathe([(radius, -half), (radius, half)], 10, "wood_dark", centre=centre, rotate=lie, lods=(2,), name="wheel", caps=(True, True))
    for n in range(SPOKES // 2):  # each runs across the hub: two spokes
        prop.box(centre, (0.03, 2 * (radius - 0.06), 0.035), "wood_dark", rotate=(180.0 * n / (SPOKES // 2), 0, 0), grain="y",
                 lods=(0, 1), name="spoke")
    prop.lathe([(0.055, -0.07), (0.07, 0.0), (0.055, 0.07)], 10, "wood_dark", centre=centre, rotate=lie, lods=(0, 1), name="hub",
               caps=(True, True))


def build(prop, width, length, floor, sides, wheel):
    w, l, top = width, length, floor + sides
    boards = 6
    for n in range(boards):
        x = -w / 2 + w * (n + 0.5) / boards
        prop.box((x, floor, 0), (w / boards - 0.006, THICK, l), "wood", grain="z", board=True, lods=(0,), name="floor board")
    prop.box((0, floor, 0), (w, THICK, l), "wood", grain="z", lods=(1,), name="floor")
    rows = 3
    for n in range(rows):
        y, high = floor + sides * (n + 0.5) / rows, sides / rows - 0.008
        for sign in (-1, 1):
            prop.box((sign * (w / 2 - THICK / 2), y, 0), (THICK, high, l), "wood", grain="z", board=True, lods=(0,), name="side board")
            prop.box((0, y, sign * (l / 2 - THICK / 2)), (w - 2 * THICK, high, THICK), "wood", grain="x", board=True, lods=(0,),
                     name="end board")
    for sign in (-1, 1):
        prop.box((sign * (w / 2 - THICK / 2), floor + sides / 2, 0), (THICK, sides, l), "wood", grain="z", lods=(1,), name="side")
        prop.box((0, floor + sides / 2, sign * (l / 2 - THICK / 2)), (w, sides, THICK), "wood", grain="x", lods=(1,), name="end")
        for z in (-l / 2 + 0.12, 0.0, l / 2 - 0.12):
            prop.box((sign * (w / 2 + 0.018), floor + sides / 2 - 0.02, z), (0.036, sides + 0.08, 0.05), "wood_dark", grain="y",
                     lods=(0, 1), name="stake")
        # The shafts run along under the tray's rim and out behind it, with an iron band where they leave it.
        reach = SHAFT_REACH + 0.75
        prop.box((sign * SHAFT_APART, SHAFT_HEIGHT - 0.02, l / 2 + SHAFT_REACH - reach / 2), (SHAFT, SHAFT, reach), "wood_dark",
                 grain="z", lods=(0, 1, 2), name="shaft")
        prop.box((sign * SHAFT_APART, SHAFT_HEIGHT - 0.02, l / 2 + 0.03), (SHAFT + 0.012, SHAFT + 0.012, 0.05), "iron", lods=(0,),
                 name="band")
        prop.box((sign * (w / 2 - 0.13), floor / 2, l / 2 - 0.1), (0.055, floor, 0.055), "wood_dark", grain="y", lods=(0, 1, 2),
                 name="leg")
        add_wheel(prop, sign * (w / 2 + 0.085), wheel)
    prop.box((0, wheel, 0), (w + 0.2, 0.05, 0.05), "iron", grain="x", lods=(0, 1), name="axle")
    prop.box((0, wheel + 0.04, 0), (w - 0.1, floor - wheel - 0.03, 0.12), "wood_dark", grain="x", lods=(0, 1), name="bolster")
    prop.box((0, floor + sides / 2, 0), (w, sides, l), "wood", grain="z", lods=(2,), name="tray")
    add_load(prop, w, l, top)
    prop.collide((0, floor / 2 + top / 2 - 0.05, 0), (w / 2, (top - floor) / 2 + 0.05, l / 2))


def add_load(prop, w, l, top):
    """The feast's leftovers: a lumpy sacking cover over the heap, bones, crusts, cabbage leaves and a jug sticking out."""
    lumps = ((-0.16, -0.45, 0.34, 0.24), (0.18, -0.12, 0.36, 0.28), (-0.14, 0.24, 0.35, 0.25), (0.14, 0.56, 0.31, 0.2), (0.12, -0.68, 0.24, 0.16))
    for x, z, r, h in lumps:
        profile = [(r * math.cos(t * math.pi / 2), h * math.sin(t * math.pi / 2)) for t in (0.0, 0.3, 0.6, 0.85, 0.98)]
        base = (x, top - 0.12, z)
        prop.lathe(profile, 12, "burlap", centre=base, lods=(0,), name="sacking", smooth=True, caps=(False, True))
        prop.lathe([profile[0], profile[2], profile[4]], 8, "burlap", centre=base, lods=(1,), name="sacking", smooth=True, caps=(False, True))
    prop.box((0, top - 0.09, 0), (w - 2 * THICK, 0.05, l - 2 * THICK), "straw", lods=(0, 1), name="straw")
    prop.box((0, top + 0.05, 0), (w * 0.7, 0.16, l * 0.8), "burlap", lods=(2,), name="heap")
    for x, y, z, yaw, tilt, size in ((-0.33, 0.02, -0.12, 35, 12, 0.26), (0.36, 0.03, 0.3, 100, -10, 0.22), (-0.3, 0.02, 0.62, 70, 8, 0.24),
                                     (-0.02, 0.03, -0.8, 80, 6, 0.28)):
        rotate = (0, yaw, tilt)
        prop.box((x, top + y, z), (size, 0.026, 0.03), "linen", rotate=rotate, lods=(0, 1), name="bone")
        for end in (-1, 1):
            a = math.radians(yaw)
            dx, dz = end * size / 2 * math.cos(a), -end * size / 2 * math.sin(a)
            dy = end * size / 2 * math.sin(math.radians(tilt))
            prop.box((x + dx, top + y + dy, z + dz), (0.035, 0.036, 0.055), "linen", rotate=rotate, lods=(0,), name="knuckle")
    for x, z, yaw in ((0.34, -0.42, 20), (-0.36, 0.42, 130), (0.3, 0.78, 60)):
        prop.box((x, top - 0.01, z), (0.2, 0.012, 0.16), "ivy_light", rotate=(14, yaw, -9), lods=(0,), name="cabbage leaf")
    for x, z in ((-0.36, -0.72), (0.38, 0.02)):
        prop.lathe([(0.02, 0.0), (0.075, 0.02), (0.085, 0.05), (0.05, 0.085), (0.01, 0.095)], 9, "leather_tan", centre=(x, top - 0.05, z),
                   lods=(0,), name="crust", smooth=True, caps=(True, True))
