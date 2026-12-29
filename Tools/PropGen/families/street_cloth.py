"""What hangs across the lane (Tools/BuildDemoProject.py, `build_street`): bunting on a sagging cord, washing on its line.
Each a single model, where the scene once had a box for every flag. A piece runs along X between its two ends, the pivot at
the middle of its lowest point; the scene hangs it by `parameters` (the cord's ends are `height` above the pivot)."""

import math
import random

FAMILY = "street_cloth"
BUDGET = "furniture"
SHARED = True
ENGINE = "blender"
VARIANTS = {
    "bunting_north": {"kind": "bunting", "span": 6.708, "sag": 0.6, "height": 0.924, "seed": 3},
    "bunting_south": {"kind": "bunting", "span": 6.185, "sag": 0.5, "height": 0.815, "seed": 8},
    "washing": {"kind": "washing", "span": 6.0, "sag": 0.12, "height": 1.249, "seed": 5},
}
COLOURS = ("wool_red", "wool_ochre", "wool_slate")


def build(kit, kind, span, sag, height, seed):
    r = random.Random(seed)
    drop = lambda x: height - sag * (1 - (2 * x / span) ** 2)
    kit.tube([(-span / 2 + span * n / 16, drop(-span / 2 + span * n / 16), 0) for n in range(17)], 0.008, 4, "hemp", lods=(0, 1), name="cord")
    (bunting if kind == "bunting" else washing)(kit, r, span, drop)
    kit.collide((0, height, 0), (0.02, 0.02, 0.02))


def bunting(kit, r, span, drop):
    """Pennants, two points or one, each blown a little its own way."""
    count = int(span / 0.34)
    for n in range(1, count):
        x = -span / 2 + span * n / count
        wide, long, blown = r.uniform(0.2, 0.25), r.uniform(0.27, 0.34), r.uniform(-0.1, 0.1)
        rows = []
        for k in range(4):
            t = k / 3
            half = wide / 2 * (1 - 0.93 * t)
            rows.append([(x + s * half, drop(x) - long * t, blown * t * t + 0.02 * s * math.sin(3 * t)) for s in (-1, 0, 1)])
        rows = rows[::-1]
        kit.sheet(rows, COLOURS[(n + r.randrange(2)) % len(COLOURS)], lods=(0,), name="pennant")
        kit.sheet([rows[0], rows[-1]], COLOURS[n % len(COLOURS)], lods=(1,), name="pennant")
        if n % 2:  # far away every other one, twice as wide
            kit.polygon([rows[0][1], (x + wide, drop(x), 0), (x - wide, drop(x), 0)], COLOURS[n % len(COLOURS)], lods=(2,), name="pennant")
            kit.polygon([rows[0][1], (x - wide, drop(x), 0), (x + wide, drop(x), 0)], COLOURS[n % len(COLOURS)], lods=(2,), name="pennant")


def washing(kit, r, span, drop):
    """(x, width, length, cloth): shirts, a sheet, a petticoat, linen gone grey, in folds between their pegs."""
    for x, wide, long, cloth in ((-2.1, 0.55, 0.75, "linen_grey"), (-1.2, 1.0, 1.1, "linen_grey"), (0.15, 0.45, 0.6, "wool_red"),
                                 (0.85, 0.5, 0.8, "wool_slate"), (1.9, 0.7, 0.55, "linen_grey")):
        phase, folds = r.uniform(0, 6), wide / 0.16

        def rows(down, across):
            out = []
            for k in range(down, -1, -1):
                t = k / down
                out.append([(x + (u / across - 0.5) * wide * (1 - 0.1 * t), drop(x + (u / across - 0.5) * wide) - 0.01 - long * t * (1 - 0.05 * math.sin(phase + 5 * u / across)),
                             0.035 * (0.3 + t) * math.sin(phase + folds * 2 * math.pi * u / across / 2) + 0.01 * t) for u in range(across + 1)])
            return out
        kit.sheet(rows(4, 10), cloth, lods=(0,), name="cloth")
        kit.sheet(rows(1, 3), cloth, lods=(1, 2), name="cloth")
