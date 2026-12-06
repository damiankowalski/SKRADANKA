"""Sacks, built in Blender (ENGINE = "blender"): a lumpy body settled wider at the bottom, an elliptical section
(it slumps), tied at the neck with a cord and a tuft above it, or open with its mouth rolled down over grain.
Modelled in their resting shape (no cloth simulation)."""

import math

FAMILY = "sack"
BUDGET = "clutter"
ENGINE = "blender"
VARIANTS = {
    "grain": {"radius": 0.21, "height": 0.7, "squash": 0.75, "tied": True, "material": "burlap", "seed": 1},
    "flour": {"radius": 0.18, "height": 0.5, "squash": 0.8, "tied": True, "material": "linen", "seed": 2},
    "open": {"radius": 0.24, "height": 0.48, "squash": 0.8, "tied": False, "material": "burlap", "seed": 3},
}

SEGMENTS = (14, 9, 6)


def profile(radius, height, tied):
    """(radius, height) from the bottom up: the body, then the neck and the tuft (tied) or the rolled mouth."""
    body = [(0.82, 0.0), (0.97, 0.06), (1.0, 0.2), (0.96, 0.4), (0.86, 0.58)]
    if tied:
        body += [(0.6, 0.72), (0.22, 0.83), (0.16, 0.86), (0.3, 0.94), (0.26, 1.0)]
    else:
        body += [(0.84, 0.88), (0.86, 1.0)]
    return [(radius * r, height * h) for r, h in body]


def build(kit, radius, height, squash, tied, material, seed):
    shape = profile(radius, height, tied)
    for lod, segments in enumerate(SEGMENTS):
        lods = (lod,)
        rows_used = shape if lod == 0 else [p for n, p in enumerate(shape) if n % (2 * lod) == 0 or n == len(shape) - 1]
        angles = [2 * math.pi * (segments - s) / segments for s in range(segments + 1)]

        def point(a, r, y):
            lump = 1.0 + 0.05 * math.sin(3 * a + seed + 9 * y) * min(y / (0.3 * height), 1.0) * (r > 0.5 * radius)
            return (r * lump * math.cos(a), y, squash * r * lump * math.sin(a))

        rows = [[point(a, r, y) for a in angles] for r, y in rows_used]
        kit.surface(rows, material, lods, name="body")
        kit.polygon(list(reversed(rows[0][:-1])), material, lods, name="bottom")
        if tied:
            kit.polygon(rows[-1][:-1], material, lods, name="tuft")
            neck = min(range(len(shape)), key=lambda n: shape[n][0])
            r, y = shape[neck]
            ring = [(1.05 * r * math.cos(a), y, 1.05 * squash * r * math.sin(a)) for a in angles[:-1]]
            if lod < 2:
                kit.tube(ring, 0.008, 4, "cord", lods=lods, name="cord", closed=True)
        else:
            r, y = rows_used[-1]
            # The rolled mouth, and grain filling the sack to just below it.
            ring = [point(a, r, y) for a in angles[:-1]]
            if lod < 2:
                kit.tube(ring, 0.018, 6 if lod == 0 else 4, material, lods=lods, name="rim", closed=True)
            fill = [point(a, r * 0.97, y - 0.04) for a in angles[:-1]]
            kit.polygon(fill, "straw", lods, name="grain")
    kit.collide((0, height / 2, 0), (radius, height / 2, squash * radius))
