"""The manor's grounds: clipped hedges, a row of the vineyard's vines on their wires, the fountain and a leaf of the gate.
Hedges and vines are dense: what the level's boxes stop, eyes and bolts, the leaves hide. A fixed seed places every leaf."""

import math
import random

from propgen import shape

FAMILY = "garden"
BUDGET = "big"
KIT = ("shape.py",)
VARIANTS = {
    "hedge": {"kind": "hedge", "size": (4.0, 1.2, 1.0), "seed": 11},
    "vines": {"kind": "vines", "size": (5.0, 1.4, 0.35), "seed": 7},
    "fountain": {"kind": "fountain", "width": 3.0, "height": 0.8},
    "gate_leaf": {"kind": "gate_leaf", "size": (1.98, 3.5, 0.12)},
}


def leaves(prop, rng, count, place, size, lods):
    """Leaves as small bent plates: `place()` gives a point on the bush and the way it faces."""
    parts = {m: shape.part(prop, m, lods, "leaves") for m in ("ivy", "ivy_light")}
    for _ in range(count):
        (x, y, z), out = place()
        s = size * rng.uniform(0.7, 1.3)
        turn, lean = rng.uniform(0, 2 * math.pi), rng.uniform(0.2, 0.9)
        # A plate's own axes: across, up, and out from the bush, tipped at random.
        n = (out[0] + rng.uniform(-0.6, 0.6), out[1] + rng.uniform(-0.2, 0.9), out[2] + rng.uniform(-0.6, 0.6))
        length = math.sqrt(sum(c * c for c in n)) or 1.0
        n = tuple(c / length for c in n)
        up = (0, 1, 0) if abs(n[1]) < 0.9 else (1, 0, 0)
        a = shape.normalize(shape.cross(up, n))
        b = shape.cross(n, a)
        c, d = math.cos(turn), math.sin(turn)
        a, b = tuple(a[i] * c + b[i] * d for i in range(3)), tuple(b[i] * c - a[i] * d for i in range(3))
        points = [tuple((x, y, z)[i] + a[i] * u * s + b[i] * v * s for i in range(3)) for u, v in ((-0.5, 0.0), (0.0, -0.6), (0.5, 0.0), (0.0, 0.7))]
        if min(p[1] for p in points) < 0.01:
            continue
        # Folded along its middle, so its halves catch the light differently.
        part = parts["ivy_light" if rng.random() < 0.3 else "ivy"]
        fold = rng.uniform(0.12, 0.3) * s
        left, tail, right, tip = points
        for edge, side, uv in ((left, -1, (0, 0)), (right, 1, (1, 0))):
            raised = tuple(edge[i] + n[i] * fold for i in range(3))
            flat = shape.normalize(tuple(n[i] - side * a[i] * 2 * fold / s for i in range(3)))
            corners = [raised, tail, tip] if side < 0 else [tail, raised, tip]
            shape.face(part, corners, flat, [uv, (0.5, 0), (0.5, 1)] if side < 0 else [(0.5, 0), uv, (0.5, 1)],
                       [shape.normalize(tuple(flat[i] + out[i] * lean for i in range(3)))] * 3)


def hedge(prop, size, seed):
    w, h, d = size
    rng = random.Random(seed)
    # A dark body a little inside the clipped faces, its leaves standing out of it.
    prop.box((0, h / 2 - 0.02, 0), (w - 0.08, h - 0.04, d - 0.08), "ivy", lods=(0, 1), name="body")
    prop.box((0, h / 2, 0), (w, h, d), "ivy", lods=(2,), name="body")
    faces = [((1, 0, 0), d * h), ((-1, 0, 0), d * h), ((0, 0, 1), w * h), ((0, 0, -1), w * h), ((0, 1, 0), w * d)]

    def place():
        out = rng.choices([f[0] for f in faces], [f[1] for f in faces])[0]
        p = [rng.uniform(-w / 2, w / 2), rng.uniform(0.03, h), rng.uniform(-d / 2, d / 2)]
        reach = rng.uniform(-0.03, 0.015)
        for i, half in ((0, w / 2), (2, d / 2)):
            if out[i]:
                p[i] = out[i] * (half + reach)
        if out[1]:
            p[1] = h + reach
        return tuple(p), out

    leaves(prop, rng, 2300, place, 0.09, (0,))
    leaves(prop, rng, 700, place, 0.16, (1,))
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def vines(prop, size, seed):
    w, h, d = size
    rng = random.Random(seed)
    for n in range(3):
        x = -w / 2 + 0.06 + n * (w - 0.12) / 2
        prop.box((x, h / 2 + 0.05, 0), (0.07, h + 0.1, 0.07), "wood_dark", grain="y", lods=(0, 1), name="post")
    for y in (0.55, 1.0, 1.35):
        prop.box((0, y, 0), (w - 0.1, 0.008, 0.008), "iron", lods=(0,), name="wire")
    stocks = [-w / 2 + (n + 0.5) * w / 6 + rng.uniform(-0.1, 0.1) for n in range(6)]
    for x in stocks:
        path = [(x + rng.uniform(-0.05, 0.05) * k, 0.14 * k, rng.uniform(-0.03, 0.03) * k) for k in range(6)]
        path[0] = (path[0][0], 0.012, path[0][2])
        shape.rod(prop, path, [0.035, 0.03, 0.028, 0.026, 0.024, 0.02], 5, "wood_dark", (0,), "stock")
    prop.box((0, h * 0.56, 0), (w - 0.1, h * 0.6, d * 0.26), "ivy", lods=(0, 1), name="body")
    prop.box((0, h / 2, 0), (w, h, d), "ivy", lods=(2,), name="body")

    def place():
        side = rng.choice((-1, 1))
        if rng.random() < 0.22:  # over the top wire
            return (rng.uniform(-w / 2, w / 2), rng.uniform(h * 0.88, h + 0.04), side * rng.uniform(0.0, d * 0.35)), (0, 1.0, side * 0.5)
        y = min(h, rng.triangular(0.12, h + 0.02, h * 0.72))
        return (rng.uniform(-w / 2, w / 2), y, side * rng.uniform(0.05, d / 2)), (0, 0.25, side)

    leaves(prop, rng, 1900, place, 0.115, (0,))
    leaves(prop, rng, 620, place, 0.2, (1,))
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def fountain(prop, width, height):
    """An octagonal basin of dressed stone, a baluster in its middle under a shallow bowl; the water stands still."""
    phase = math.pi / 8
    r = width / 2 / math.cos(phase)
    basin = [(r * 0.97, 0.0), (r * 0.97, 0.14), (r * 0.9, 0.2), (r * 0.9, height - 0.16), (r, height - 0.1), (r, height), (r * 0.82, height)]
    prop.lathe(basin, 8, "ashlar", lods=(0, 1), name="basin", phase=phase)
    prop.lathe([(r * 0.82, height - 0.25), (r * 0.82, height)], 8, "ashlar", lods=(0, 1), name="basin", phase=phase, inside=True)
    prop.lathe([(r * 0.83, height - 0.17), (r * 0.83, height - 0.16)], 8, "water", lods=(0, 1), name="water", phase=phase, caps=(False, True))
    prop.lathe([(r, 0.0), (r, height)], 8, "ashlar", lods=(2,), name="basin", phase=phase, caps=(False, True))
    stem = [(0.34, 0.5), (0.34, 0.72), (0.2, 0.8), (0.15, 1.0), (0.23, 1.25), (0.13, 1.5), (0.2, 1.56), (0.55, 1.72), (0.66, 1.84), (0.66, 1.88), (0.58, 1.88), (0.5, 1.8)]
    prop.lathe(stem, 20, "ashlar", lods=(0,), name="stem", smooth=True)
    prop.lathe([stem[i] for i in (0, 1, 3, 5, 8, 9, 11)], 10, "ashlar", lods=(1,), name="stem", smooth=True)
    prop.lathe([(0.54, 1.83), (0.54, 1.835)], 20, "water", lods=(0, 1), name="bowl's water", caps=(False, True))
    prop.lathe([(0.09, 1.8), (0.07, 2.0), (0.13, 2.1), (0.05, 2.2), (0.1, 2.28), (0.02, 2.4)], 12, "ashlar", lods=(0,), name="finial", smooth=True, caps=(False, True))
    prop.box((0, 1.4, 0), (0.6, 1.2, 0.6), "ashlar", lods=(2,), name="stem")
    inner = width * math.tan(phase)
    for turned in ((width / 2, inner / 2), (inner / 2, width / 2), (width / 2 * 0.72, width / 2 * 0.72)):
        prop.collide((0, height / 2, 0), (turned[0], height / 2, turned[1]))
    prop.collide((0, 1.35, 0), (0.25, 0.55, 0.25))


def gate_leaf(prop, size):
    """A leaf of upright oak boards on ledges, strapped with iron."""
    w, h, d = size
    boards = 9
    step = w / boards
    for n in range(boards):
        prop.box((-w / 2 + step * (n + 0.5), h / 2, 0), (step - 0.006, h, d - 0.05), "wood_dark", grain="y", board=True, lods=(0,), name="board")
    prop.box((0, h / 2, 0), (w, h, d - 0.05), "wood_dark", grain="y", lods=(1, 2), name="boards")
    for side in (-1, 1):
        for y in (0.45, h / 2, h - 0.45):
            prop.box((0, y, side * (d / 2 - 0.0125)), (w - 0.06, 0.12, 0.025), "iron", grain="x", lods=(0, 1), name="strap")
            for n in range(boards):
                prop.box((-w / 2 + step * (n + 0.5), y, side * (d / 2 - 0.003)), (0.03, 0.03, 0.012), "iron", lods=(0,), name="nail")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


KINDS = {"hedge": hedge, "vines": vines, "fountain": fountain, "gate_leaf": gate_leaf}


def build(prop, kind, **parameters):
    KINDS[kind](prop, **parameters)
