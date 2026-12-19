"""Plants people keep by their doors and under their windows (the street's concept art): a clay pot with a shrub, a
half cask with a bush in it, and a window box of herbs. Leaves are thin plates round a rough dome, placed by a fixed
seed; the pivot is the middle of the pot's foot (a window box: of its bottom, its front towards -Z)."""

import math
import random

FAMILY = "planter"
BUDGET = "furniture"
VARIANTS = {
    "pot": {"kind": "pot", "radius": 0.2, "height": 0.36, "bush": 0.32, "seed": 1},
    "tub": {"kind": "tub", "radius": 0.32, "height": 0.42, "bush": 0.5, "seed": 2},
    "window_box": {"kind": "window_box", "radius": 0.0, "height": 0.18, "bush": 0.22, "seed": 3},
}

LEAF = (0.07, 0.055, 0.005)


def leaves(prop, rng, centre, size, count):
    """Leaves round a dome over `centre` (its base), `size` (x, y, z) its half extents."""
    cx, cy, cz = centre
    sx, sy, sz = size
    for n in range(count):
        a = rng.uniform(0, 2 * math.pi)
        up = rng.uniform(0.05, 1.0)
        r = math.sqrt(max(0.0, 1 - up * up)) * rng.uniform(0.7, 1.05)
        p = (cx + math.cos(a) * r * sx, cy + up * sy, cz + math.sin(a) * r * sz)
        lods = (0, 1) if n % 2 == 0 else (0,)
        prop.box(p, LEAF, "ivy_light" if n % 3 == 0 else "ivy", rotate=(rng.uniform(-60, 60), rng.uniform(0, 360),
                                                                         rng.uniform(-40, 40)), lods=lods, name="leaf")
    # The bush's dark heart under the leaves, so it reads full and not see-through.
    dome = [(0.0, cy), (0.72, cy), (0.68, cy + sy * 0.35), (0.5, cy + sy * 0.65), (0.25, cy + sy * 0.82), (0.0, cy + sy * 0.86)]
    profile = [(r * max(sx, sz), y) for r, y in dome]
    if abs(sx - sz) < 1e-6 and cx == 0 and cz == 0:
        prop.lathe(profile[1:-1], 10, "ivy", centre=(cx, 0, cz), caps=(True, True), lods=(0, 1), name="heart")
    else:
        prop.box((cx, cy + sy * 0.35, cz), (sx * 1.3, sy * 0.7, sz * 1.3), "ivy", lods=(0, 1), name="heart")
    # From afar the leaves are one block.
    prop.box((cx, cy + sy * 0.45, cz), (sx * 1.6, sy * 0.9, sz * 1.6), "ivy", lods=(2,), name="bush")


def build(prop, kind, radius, height, bush, seed):
    rng = random.Random(seed)
    if kind == "window_box":
        length, depth = 0.8, 0.2
        prop.box((0, height / 2, 0), (length, height, depth), "wood_dark", grain="x", lods=(0, 1, 2), name="box")
        prop.box((0, height - 0.01, 0), (length - 0.04, 0.02, depth - 0.04), "soil", lods=(0, 1), name="soil")
        for n in range(4):
            leaves(prop, rng, (-0.3 + 0.2 * n, height - 0.02, 0.0), (0.12, bush * rng.uniform(0.7, 1.0), 0.09), 22)
        prop.collide((0, height / 2, 0), (length / 2, height / 2, depth / 2))
        return
    if kind == "pot":
        profile = [(radius * 0.7, 0.0), (radius * 0.85, height * 0.25), (radius, height * 0.85), (radius * 1.08, height * 0.9),
                   (radius * 1.08, height), (radius * 0.95, height)]
        prop.lathe(profile, 14, "clay", caps=(True, False), lods=(0, 1), name="pot")
        prop.lathe(profile, 7, "clay", caps=(True, False), lods=(2,), name="pot")
    else:
        # A half cask: staves under two iron hoops.
        profile = [(radius * 0.9, 0.0), (radius, height * 0.5), (radius * 1.02, height), (radius * 0.94, height)]
        prop.lathe(profile, 16, "wood", caps=(True, False), lods=(0, 1), name="tub")
        prop.lathe(profile, 8, "wood", caps=(True, False), lods=(2,), name="tub")
        for y in (0.12, height - 0.08):
            r = radius * (0.9 + 0.1 * min(1.0, y / (height * 0.5))) + 0.006
            prop.lathe([(r, y - 0.02), (r, y + 0.02)], 16, "iron", lods=(0,), name="hoop")
    prop.lathe([(radius * 0.92, height - 0.06), (radius * 0.92, height - 0.03)], 12, "soil", caps=(False, True), lods=(0, 1),
               name="soil")
    leaves(prop, rng, (0, height - 0.04, 0), (bush * 0.75, bush, bush * 0.75), 70 if kind == "pot" else 110)
    prop.collide((0, height / 2, 0), (radius, height / 2, radius))
