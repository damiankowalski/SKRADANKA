"""Ivy on a town's walls (the street's concept art, Textures/Pictures/concept_street.png): stems climbing from the
foot of a wall and branching, dark evergreen leaves along them, thick near the ground and thinning upwards, ragged at
the edges. The patch lies flat on the wall: the pivot is the middle of its foot on the wall's face, the leaves grow out
towards -Z (the street): the leaves' layer is centred on the pivot, which stands 3 cm in front of the wall. A fixed
seed places everything."""

import math
import random

FAMILY = "ivy"
BUDGET = "big"
VARIANTS = {
    "patch": {"width": 2.2, "height": 3.2, "stems": 6, "seed": 1},
    "tall": {"width": 1.6, "height": 3.9, "stems": 5, "seed": 2},
    "corner": {"width": 1.2, "height": 2.4, "stems": 3, "seed": 3},
}

LEAF = (0.14, 0.12, 0.005)   # a leaf as a thin plate
STEP = 0.16                  # a stem's growth per leaf pair


def build(prop, width, height, stems, seed):
    rng = random.Random(seed)
    half = width / 2
    for s in range(stems):
        # A stem: a random walk upwards from the foot, leaning about, sometimes branching sideways.
        root = -half * 0.7 + 1.4 * half * s / max(1, stems - 1)
        # The stem's foot, woody, from the ground.
        prop.box((root, 0.15, 0.0), (0.025, 0.3, 0.02), "wood_dark", grain="y", lods=(0, 1), name="stem")
        tips = [(root, 0.02, height * rng.uniform(0.6, 1.0))]
        while tips:
            x, y, top = tips.pop()
            while y < top:
                x = max(-half, min(half, x + rng.uniform(-0.06, 0.06)))
                y += STEP * rng.uniform(0.7, 1.2)
                thin = y / height                    # 0 at the foot, 1 at the top: fewer leaves up there
                # Under the leaves, the mass of the plant: dark blobs flat on the wall, so it reads dense, not as
                # strings of leaves; fewer of them up where it thins.
                if rng.random() < 0.6 * (1.0 - 0.6 * thin):
                    prop.box((x + rng.uniform(-0.08, 0.08), max(y, 0.24), 0.026), (rng.uniform(0.25, 0.4), rng.uniform(0.2, 0.32), 0.004),
                             "ivy", rotate=(0, 0, rng.uniform(0, 90)), lods=(0, 1), name="mass")
                for n in range(2):
                    if rng.random() < 0.12 + 0.5 * thin:
                        continue
                    lx = x + rng.uniform(-0.17, 0.17)
                    ly = max(y + rng.uniform(-0.05, 0.05), 0.11)
                    out = rng.uniform(0.012, 0.05)   # leaves stand off the wall, some more than others
                    lods = (0, 1) if n == 0 else (0,)
                    prop.box((lx, ly, 0.031 - out), LEAF, "ivy_light" if rng.random() < 0.3 else "ivy",
                             rotate=(rng.uniform(-35, 10), rng.uniform(-25, 25), rng.uniform(0, 360)), lods=lods, name="leaf")
                if rng.random() < 0.06 and len(tips) < 3:
                    tips.append((x, y, min(height, y + rng.uniform(0.4, 1.2))))
                    x += rng.choice((-1, 1)) * 0.2
    # Far away: the mass of leaves as a few dark slabs on the wall, wider at the foot.
    for n in range(3):
        y0, y1 = height * n / 3, height * (n + 1) / 3
        w = width * (0.9 - 0.25 * n)
        prop.box((0, (y0 + y1) / 2, 0.0), (w, y1 - y0, 0.03), "ivy", lods=(2,), name="mass")
    prop.collide((0, height / 2, 0.0), (half, height / 2, 0.03))
