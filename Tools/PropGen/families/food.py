"""What a feast leaves on the table and a kitchen on its shelves: a loaf and a cut one, a cheese with a wedge gone, a
picked roast, a bowl's worth of apples, a ham."""

import math

from propgen import shape

FAMILY = "food"
BUDGET = "clutter"
KIT = ("shape.py",)
VARIANTS = {name: {"kind": name} for name in ("loaf", "cheese", "roast", "apples", "ham")}


def lump(prop, centre, radii, material, rings=6, sides=9, lods=(0, 1), name="lump", squash=0.0):
    """A round thing lying on its base: an ellipsoid, flattened below."""
    part = shape.part(prop, material, lods, name)

    def at(r, s):
        polar, a = math.pi * r / rings, 2 * math.pi * s / sides
        n = (math.sin(polar) * math.cos(a), -math.cos(polar), math.sin(polar) * math.sin(a))
        p = [centre[i] + radii[i] * n[i] for i in range(3)]
        return (p[0], max(centre[1] - radii[1] * (1 - squash), p[1]), p[2]), shape.normalize(tuple(n[i] / radii[i] for i in range(3)))

    for r in range(rings):
        for s in range(sides):
            four = [at(r, s), at(r, s + 1), at(r + 1, s + 1), at(r + 1, s)]
            for tri in ((0, 1, 2), (0, 2, 3)):
                points = [four[i][0] for i in tri]
                middle = tuple(sum(p[i] for p in points) / 3 - centre[i] for i in range(3))
                flat = shape.cross(shape.sub(points[1], points[0]), shape.sub(points[2], points[0]))
                flat = flat if shape.dot(flat, middle) > 0 else tuple(-c for c in flat)
                shape.face(part, points, flat, [(p[0], p[2]) for p in points],
                           [four[i][1] if shape.dot(four[i][1], flat) > 0 else shape.normalize(flat) for i in tri])


def build(prop, kind):
    if kind == "loaf":
        lump(prop, (0, 0.05, 0), (0.15, 0.065, 0.085), "crust", 7, 10, squash=0.24)
        for x in (-0.06, 0.0, 0.06):
            prop.box((x, 0.111, 0), (0.012, 0.008, 0.09), "crumb", rotate=(0, 25, 0), lods=(0,), name="cut")
    elif kind == "cheese":
        sides = 16
        part = shape.part(prop, "cheese", (0, 1), "wheel")
        ring = [(0.13 * math.cos(2 * math.pi * k / sides), 0.13 * math.sin(2 * math.pi * k / sides)) for k in range(sides - 2)]
        shape.face(part, [(0, 0.08, 0)] + [(x, 0.08, z) for x, z in ring[:7]], (0, 1, 0), [(0, 0)] + ring[:7])
        shape.face(part, [(0, 0.08, 0)] + [(x, 0.08, z) for x, z in ring[6:]], (0, 1, 0), [(0, 0)] + ring[6:])
        for (x0, z0), (x1, z1) in zip(ring, ring[1:]):
            shape.face(part, [(x0, 0, z0), (x1, 0, z1), (x1, 0.08, z1), (x0, 0.08, z0)], (x0 + x1, 0, z0 + z1), [(0, 0), (0.05, 0), (0.05, 0.08), (0, 0.08)])
        for (x, z), turn in ((ring[0], -1), (ring[-1], 1)):
            shape.face(part, [(0, 0, 0), (x, 0, z), (x, 0.08, z), (0, 0.08, 0)], (-z * turn, 0, x * turn), [(0, 0), (0.13, 0), (0.13, 0.08), (0, 0.08)])
    elif kind == "roast":
        lump(prop, (0, 0.06, 0), (0.15, 0.075, 0.1), "roast", 7, 10, squash=0.2)
        for side in (-1, 1):
            lump(prop, (-0.08, 0.05, side * 0.085), (0.075, 0.04, 0.035), "roast", 5, 7, lods=(0,), name="leg")
            shape.rod(prop, [(-0.13, 0.055, side * 0.09), (-0.2, 0.075, side * 0.095)], [0.011, 0.015], 5, "bone_white", (0,), "bone")
        for x in (0.02, 0.05, 0.08):
            prop.box((x, 0.118, 0), (0.008, 0.03, 0.09), "bone_white", rotate=(0, 0, 12), lods=(0,), name="rib")
    elif kind == "apples":
        for x, y, z, m in ((0, 0.035, 0.0, "apple"), (0.072, 0.035, 0.012, "apple"), (-0.05, 0.035, 0.055, "apple_green"), (-0.045, 0.035, -0.055, "apple"),
                           (0.03, 0.035, -0.07, "apple_green"), (0.0, 0.092, -0.012, "apple")):
            lump(prop, (x, y, z), (0.037, 0.035, 0.037), m, 5, 7, lods=(0,), name="apple")
            lump(prop, (x, y, z), (0.037, 0.035, 0.037), m, 3, 6, lods=(1,), name="apple")
    else:
        lump(prop, (-0.04, 0.075, 0), (0.17, 0.085, 0.11), "roast", 7, 10, squash=0.12, lods=(0,))
        lump(prop, (-0.04, 0.075, 0), (0.17, 0.085, 0.11), "roast", 4, 8, squash=0.12, lods=(1,))
        shape.rod(prop, [(0.1, 0.07, 0), (0.2, 0.075, 0), (0.23, 0.08, 0)], [0.022, 0.018, 0.026], 6, "bone_white", (0, 1), "shank")
    low, high = prop.bounds(0)
    size = tuple(b - a for a, b in zip(low, high))
    middle = tuple((a + b) / 2 for a, b in zip(low, high))
    # Far away, a small lump of its first colour.
    prop.box(middle, tuple(s * 0.85 if i != 1 else s for i, s in enumerate(size)), prop.parts[0].material, lods=(2,), name="mass")
