"""What holds and fills the collapsed tunnel: a pit prop frame (two round posts, a log across them), one that has given
way, fallen rock in heaps, and roots that have come through the roof."""

import math

from propgen import shape

FAMILY = "tunnel"
BUDGET = "furniture"
KIT = ("shape.py",)  # the parts of propgen it builds with besides mesh.py
VARIANTS = {
    "frame": {"kind": "frame"},
    "frame_broken": {"kind": "frame_broken"},
    "rubble_long": {"kind": "rubble", "size": (1.4, 0.8, 0.45), "stones": 11},
    "rubble_short": {"kind": "rubble", "size": (0.9, 0.75, 0.45), "stones": 8},
    "rubble_scatter": {"kind": "rubble", "size": (0.9, 0.12, 0.6), "stones": 9},
    "roots": {"kind": "roots"},
}

HALF, HEIGHT = 0.78, 2.25  # the posts' distance from the tunnel's middle, the log's underside


def log(prop, a, b, radius, lods, sides, wobble=0.012):
    n = 6 if 0 in lods else 2
    path, radii = [], []
    for k in range(n + 1):
        t = k / n
        path.append(tuple(a[i] + (b[i] - a[i]) * t + (wobble * math.sin(5 * t + i * 2) if 0 < k < n else 0) for i in range(3)))
        radii.append(radius * (1 + 0.06 * math.sin(7 * t)))
    shape.rod(prop, path, radii, sides, "wood_dark", lods, "log")


def build(prop, kind, size=None, stones=0):
    for lod, sides in enumerate((10, 6, 4)):
        lods = (lod,)
        state = prop.random.getstate()
        if kind == "frame":
            for x in (-HALF, HALF):
                log(prop, (x, 0.003, 0), (x * 0.96, HEIGHT, 0), 0.075, lods, sides)
            log(prop, (-HALF - 0.12, HEIGHT + 0.07, 0), (HALF + 0.12, HEIGHT + 0.07, 0), 0.085, lods, sides)
            if lod < 2:
                for x in (-HALF + 0.05, HALF - 0.05):  # wedges driven in over the posts
                    prop.box((x, HEIGHT + 0.01, 0.07), (0.16, 0.04, 0.06), "wood", lods=lods, name="wedge")
        elif kind == "frame_broken":
            log(prop, (-HALF, 0.003, 0), (-HALF, HEIGHT, 0), 0.075, lods, sides)
            log(prop, (HALF, 0.0015, 0), (HALF * 0.9, 1.05, 0.06), 0.075, lods, sides)          # snapped
            log(prop, (HALF * 0.88, 1.02, 0.1), (HALF * 1.05, HEIGHT - 0.1, -0.08), 0.07, lods, sides)
            log(prop, (-HALF - 0.1, HEIGHT + 0.07, 0), (0.08, HEIGHT - 0.08, 0.02), 0.085, lods, sides)
            log(prop, (0.02, HEIGHT - 0.1, 0.05), (HALF + 0.1, HEIGHT + 0.02, -0.03), 0.08, lods, sides)
            if lod == 0:  # splinters at the breaks
                for n in range(7):
                    a = n * 0.9
                    x, z = HALF * 0.88 + 0.04 * math.cos(a), 0.07 + 0.04 * math.sin(a)
                    shape.rod(prop, [(x, 0.98, z), (x + 0.02 * math.cos(a), 1.16 + 0.03 * (n % 3), z + 0.02 * math.sin(a))], [0.012, 0.002],
                              3, "wood", lods, "splinter")
        elif kind == "rubble":
            w, h, d = size
            for n in range(stones if lod < 2 else max(3, stones // 3)):
                r = prop.random
                x, z = r.uniform(-0.38, 0.38) * w, r.uniform(-0.3, 0.3) * d
                # Big stones at the bottom, smaller ones on them; the heap's crown is in its middle.
                level = 0.0 if n < stones * 0.55 else r.uniform(0.35, 0.72) * (1 - abs(x) / w)
                s = r.uniform(0.75, 1.1) * (0.36 if level == 0 else 0.25) * min(1.0, 0.35 + h)
                radii = (s * r.uniform(0.8, 1.2) * min(w, 1.0), s * r.uniform(0.6, 0.95) * min(1, 0.3 + h), s * r.uniform(0.7, 1.0) * min(1.0, d * 1.8))
                y = level * h + radii[1] * (0.55 if level == 0 else 0.8)
                shape.boulder(prop, (x, y, z), radii, n + 1, (6, 4, 3)[lod], (9, 6, 4)[lod], "rock", lods, per_metre=0.45, rough=0.5, floor=0.0)
        else:  # roots: hanging from the roof; the pivot is where the longest ends
            for n in range((9, 6, 3)[lod]):
                r = prop.random
                x, z, length = r.uniform(-0.5, 0.5), r.uniform(-0.25, 0.25), 0.95 if n == 0 else r.uniform(0.3, 0.85)
                bend, phase, top = r.uniform(0.04, 0.12), r.uniform(0, 6), 0.95
                points = 7 if lod == 0 else 4 if lod == 1 else 2
                path = [(x + bend * math.sin(phase + 4 * t) * t, top - length * t, z + bend * math.cos(phase + 3 * t) * t)
                        for t in (k / points for k in range(points + 1))]
                shape.rod(prop, path, [0.02 * (1 - 0.85 * k / points) for k in range(points + 1)], (6, 4, 3)[lod], "root", lods, "root")
                if lod == 0:
                    for k in (3, 5):  # hair roots off it
                        px, py, pz = path[k]
                        a = r.uniform(0, 6.28)
                        shape.rod(prop, [(px, py, pz), (px + 0.07 * math.cos(a), py - 0.06, pz + 0.07 * math.sin(a)),
                                         (px + 0.09 * math.cos(a), py - 0.17 if py > 0.18 else py - 0.07, pz + 0.09 * math.sin(a))], [0.006, 0.004, 0.0015],
                                  3, "root", lods, "hair")
        if lod < 2:
            prop.random.setstate(state)
    if kind.startswith("frame"):
        for x in (-HALF, HALF):
            prop.collide((x, HEIGHT / 2, 0), (0.06, HEIGHT / 2, 0.06))
        prop.collide((0, HEIGHT + 0.07, 0), (HALF + 0.1, 0.08, 0.08))
    elif kind == "rubble":
        # Its back (-Z) against a wall: a boot may brush the loose stones at its front, the way past stays open.
        prop.collide((0, size[1] / 2, -0.12), (size[0] / 2, size[1] / 2, 0.11))
