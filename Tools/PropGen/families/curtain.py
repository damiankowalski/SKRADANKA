"""Curtains, built in Blender (ENGINE = "blender"): a panel of cloth hung in pleats from a rod, gathered tight at the
top and falling in deeper folds to the floor; one tied back to its side with a cord, the cloth bunched and deeper
there. A velvet window curtain, the same tied back, and a sacking curtain over a poor house's doorway. Modelled in
their resting shape (no cloth simulation). The front faces -Z, the rod along X; the pivot is the middle of the hem."""

import math

FAMILY = "curtain"
BUDGET = "furniture"
ENGINE = "blender"
VARIANTS = {
    "window": {"width": 1.2, "height": 2.3, "pleats": 8, "material": "velvet_red", "tie": None, "rod": "iron"},
    "tied": {"width": 1.2, "height": 2.3, "pleats": 8, "material": "velvet_red", "tie": 1.0, "rod": "iron"},
    "doorway": {"width": 1.0, "height": 2.0, "pleats": 5, "material": "burlap", "tie": None, "rod": "wood"},
}

DEPTH = (0.03, 0.06)  # the folds' depth at the top and at the hem
LODS = [(6, 8), (3, 4), (2, 2)]  # samples per pleat and down the fall


def squeeze(y, tie):
    """How much of its width the cloth keeps at height y when tied back at `tie` (1: all of it)."""
    if tie is None:
        return 1.0
    reach = 0.9 if y > tie else 0.45
    return 1.0 - 0.72 * math.exp(-((y - tie) / reach) ** 2)


def build(kit, width, height, pleats, material, tie, rod):
    edge = -width / 2  # a tied curtain is drawn to its -X side

    def point(t, y):
        s = squeeze(y, tie)
        depth = (DEPTH[1] + (DEPTH[0] - DEPTH[1]) * y / height) / math.sqrt(s)
        x = edge + (t * width) * s
        return (x, y, -depth / 2 * math.cos(2 * math.pi * pleats * t))

    for lod, (across, down) in enumerate(LODS):
        lods = (lod,)
        columns = pleats * across if lod < 2 else pleats * 2
        rows = [[point(k / columns, height * (1 - n / down)) for k in range(columns + 1)] for n in range(down + 1)]
        kit.sheet(rows, material, lods, name="curtain", both=lod < 2)
        if lod < 2 and tie is not None:
            s = squeeze(tie, tie)
            half = width * s / 2
            ring = [(edge + half + (half + 0.02) * math.cos(a), tie, 0.09 * math.sin(a))
                    for a in (2 * math.pi * k / 10 for k in range(10))]
            kit.tube(ring, 0.01, 4, "cord", lods=lods, name="tie", closed=True)
    reach = width / 2 + 0.08
    kit.tube([(-reach, height + 0.02, 0.0), (reach, height + 0.02, 0.0)], 0.015, 6, rod, lods=(0, 1), name="rod")
    kit.block((0, height + 0.02, 0.0), (2 * reach, 0.03, 0.03), rod, lods=(2,), name="rod")
    for sign in (-1, 1):
        kit.cushion((sign * (reach + 0.025), height + 0.02, 0.0), (0.05, 0.05, 0.05), rod, power=2.0, grid=(4, 4),
                    lods=(0, 1), name="finial")
    kit.collide((0, height + 0.02, 0.0), (reach, 0.02, 0.02))
