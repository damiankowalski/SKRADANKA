"""The first floor's bedrooms and bathroom: a four-poster under a canopy with its curtains tied back, a dressing table with
a mirror, a washstand with its basin and ewer, a clothes horse with washing on it. The front of a piece faces -Z, its back
stands at +Z against the wall (the bed's head); the clothes horse stands along X."""

import math

from propgen import shape

FAMILY = "chamber"
BUDGET = "big"
KIT = ("shape.py",)
VARIANTS = {
    "four_poster": {"kind": "four_poster", "size": (1.9, 2.55, 2.25)},
    "dressing_table": {"kind": "dressing_table", "size": (1.2, 0.76, 0.5), "mirror": 0.62},
    "washstand": {"kind": "washstand", "size": (0.8, 0.8, 0.48)},
    "clothes_horse": {"kind": "clothes_horse", "leaf": 1.0, "height": 1.4, "fold": 14.0},
}

WOOD = "wood_ebony"


def sheet(prop, at, across, down, material, lods, name="cloth", both=True, thick=0.004):
    """A soft surface: `at(s, t)` gives a point for s and t in 0..1, sampled `across` by `down` times and shaded smoothly.
    `both`: a second face behind it (the engine draws fronts only), `thick` metres away."""
    points = [[at(i / across, k / down) for i in range(across + 1)] for k in range(down + 1)]
    step = 1e-3

    def normal(s, t):
        a, b = at(max(0.0, s - step), t), at(min(1.0, s + step), t)
        c, d = at(s, max(0.0, t - step)), at(s, min(1.0, t + step))
        u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(c, d)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        size = math.sqrt(sum(x * x for x in n)) or 1.0
        return tuple(x / size for x in n)

    normals = [[normal(i / across, k / down) for i in range(across + 1)] for k in range(down + 1)]
    for side in ((1, -1) if both else (1,)):
        part = shape.part(prop, material, lods, name)
        for k in range(down):
            for i in range(across):
                corners = ((k, i), (k, i + 1), (k + 1, i + 1), (k + 1, i))
                for tri in ((0, 1, 2), (0, 2, 3)):
                    picked = [corners[c] for c in tri]
                    ns = [tuple(side * x for x in normals[a][b]) for a, b in picked]
                    if side > 0:
                        ps = [points[a][b] for a, b in picked]
                    else:
                        ps = [tuple(p - thick * n for p, n in zip(points[a][b], normals[a][b])) for a, b in picked]
                    mean = tuple(sum(n[c] for n in ns) for c in range(3))
                    shape.face(part, ps, mean, [(b / across, a / down) for a, b in picked], ns)


def puffed(prop, centre, size, material, grid, lods, name, sag=0.0):
    """The rounded upper side of something stuffed, lying on `centre`'s height: a pillow, a quilt."""
    w, h, d = size

    def at(s, t):
        u, v = 1 - 2 * s, 2 * t - 1  # so that the first face looks up
        rise = ((1 - abs(u) ** 4) * (1 - abs(v) ** 4)) ** 0.5
        dip = sag * math.exp(-(u * u + v * v) * 5.0)
        return (centre[0] + u * w / 2, centre[1] + h * (rise - dip), centre[2] + v * d / 2)

    sheet(prop, at, *grid, material, lods, name, both=False)


def tied_curtain(prop, corner, along, width, top, foot, tie, pleats, lod):
    """A curtain gathered to a post at `corner` (x, z): it hangs from there `width` metres `along` (a unit vector), drawn in
    where it is tied."""
    out = (-along[1], along[0])

    def at(s, t):
        y = top + (foot - top) * t
        reach = 0.75 if y > tie else 0.4
        keep = 1.0 - 0.62 * math.exp(-((y - tie) / reach) ** 2)
        fold = 0.026 * (0.8 + 0.6 * t) * math.cos(2 * math.pi * pleats * s) / math.sqrt(keep)
        run = 0.02 + s * width * keep
        return (corner[0] + along[0] * run + out[0] * fold, y, corner[1] + along[1] * run + out[1] * fold)

    across, down = ((pleats * 4, 6), (pleats * 2, 4), (1, 1))[lod]
    sheet(prop, at, across, down, "velvet_red", (lod,), "curtain", both=lod < 2)
    if lod == 0:
        keep = 0.38 * width / 2
        middle = (corner[0] + along[0] * (0.02 + keep), corner[1] + along[1] * (0.02 + keep))
        path = []
        for k in range(13):
            a = 2 * math.pi * k / 12
            u, v = (keep + 0.02) * math.cos(a), 0.07 * math.sin(a)
            path.append((middle[0] + along[0] * u + out[0] * v, tie, middle[1] + along[1] * u + out[1] * v))
        shape.rod(prop, path, [0.011] * len(path), 5, "gold_cord", (0,), "tie")


def four_poster(prop, size):
    """The mayor's bed: turned posts, a panelled head, a canopy with a valance, velvet tied to the posts; slept in, its quilt
    thrown back on one side."""
    w, h, d = size
    near = (0, 1)
    px, pz = w / 2 - 0.05, d / 2 - 0.05
    for x in (-px, px):
        for z in (-pz, pz):
            prop.box((x, 0.36, z), (0.1, 0.72, 0.1), WOOD, grain="y", lods=near, name="post foot")
            prop.lathe([(0.044, 0.72), (0.05, 0.78), (0.028, 0.86), (0.045, 1.02), (0.034, 1.3), (0.026, 1.9), (0.04, 1.96), (0.03, h - 0.24)],
                       10, WOOD, centre=(x, 0, z), lods=(0,), name="post", smooth=True)
            prop.box((x, (0.72 + h) / 2 - 0.1, z), (0.06, h - 0.92, 0.06), WOOD, grain="y", lods=(1,), name="post")
            prop.box((x, h / 2, z), (0.08, h, 0.08), WOOD, grain="y", lods=(2,), name="post")
    # The frame, the head with two raised fields under a crest, a low foot.
    for x in (-px, px):
        prop.box((x, 0.38, 0), (0.05, 0.2, d - 0.2), WOOD, grain="z", lods=near, name="rail")
    prop.box((0, 0.42, -pz), (w - 0.2, 0.34, 0.045), WOOD, grain="x", lods=near, name="foot board")
    prop.box((0, 0.98, pz), (w - 0.2, 1.2, 0.04), WOOD, grain="x", lods=(0, 1, 2), name="head board")
    prop.box((0, 1.6, pz - 0.005), (w - 0.2, 0.08, 0.08), WOOD, grain="x", lods=near, name="crest")
    for side in (-1, 1):
        prop.box((side * 0.42, 1.24, pz - 0.028), (0.66, 0.46, 0.02), WOOD, grain="y", lods=(0,), name="field")
        prop.box((side * 0.42, 1.24, pz - 0.042), (0.52, 0.32, 0.016), WOOD, grain="y", lods=(0,), name="field")
    # The canopy: a frame, its pleated underside, a valance all round with a gilt braid.
    prop.box((0, h - 0.05, 0), (w, 0.1, d), WOOD, grain="x", lods=(0, 1, 2), name="canopy")
    prop.box((0, h - 0.015, 0), (w + 0.05, 0.03, d + 0.03), WOOD, grain="x", lods=near, name="cornice")
    prop.box((0, h - 0.108, 0), (w - 0.06, 0.016, d - 0.06), "ticking", lods=near, name="tester")
    drop = 0.3
    for a, b, out in (((-w / 2, -d / 2), (w / 2, -d / 2), (0, -1)), ((w / 2, -d / 2), (w / 2, d / 2), (1, 0)), ((-w / 2, d / 2), (-w / 2, -d / 2), (-1, 0))):
        length = math.dist(a, b)
        waves = round(length / 0.13)

        def at(s, t, a=a, b=b, out=out, waves=waves):
            push = 0.006 + 0.012 * t * (1 + math.cos(2 * math.pi * waves * s))
            low = 0.045 * t * abs(math.cos(math.pi * 5 * s))  # five swags
            return (a[0] + (b[0] - a[0]) * s + out[0] * push, h - 0.03 - drop * t - low, a[1] + (b[1] - a[1]) * s + out[1] * push)

        sheet(prop, at, waves * 2, 2, "velvet_red", (0,), "valance")
        sheet(prop, at, 10, 1, "velvet_red", (1,), "valance")
        middle = ((a[0] + b[0]) / 2 + out[0] * 0.02, h - 0.045, (a[1] + b[1]) / 2 + out[1] * 0.02)
        prop.box(middle, (length, 0.025, 0.012) if out[0] == 0 else (0.012, 0.025, length), "gold_cord", lods=(0,), name="braid")
    prop.box((0, h - 0.2, 0), (w + 0.02, 0.3, d + 0.02), "velvet_red", lods=(2,), name="valance")
    for x in (-1, 1):
        for lod in (0, 1, 2):
            tied_curtain(prop, (x * px, pz - 0.05), (0, -1), 0.52, h - 0.14, 0.12, 1.12, 5, lod)
            tied_curtain(prop, (x * px, -pz + 0.05), (0, 1), 0.4, h - 0.14, 0.12, 1.12, 4, lod)
    # The bedding: a mattress, a linen sheet, the quilt thrown back from the side the mayor got up on, two pillows.
    prop.box((0, 0.57, 0.0), (w - 0.18, 0.2, d - 0.2), "ticking", lods=(0, 1, 2), name="mattress")
    puffed(prop, (0, 0.665, 0.0), (w - 0.19, 0.05, d - 0.21), "linen", (8, 8), near, "sheet")
    back = 0.32  # where the quilt ends, towards the head

    def quilt(s, t):
        u = 1 - 2 * s
        x = u * (w / 2 - 0.02)
        # Thrown back: on one side its upper edge runs away towards the foot.
        head = back - 0.62 * max(0.0, (u + 0.15) / 1.15) ** 1.5
        z = -d / 2 + 0.13 + (head + d / 2 - 0.13) * t
        crease = 0.012 * math.sin(9.0 * s + 5.0 * t) + 0.008 * math.sin(23.0 * s - 11.0 * t)
        heap = 0.075 * math.exp(-((1 - t) / 0.1) ** 2)  # the folded edge
        over = max(0.0, abs(u) - 0.88) / 0.12
        tuck = 0.16 * max(0.0, 1 - t * 14.0)  # over the mattress at the foot
        return (x, 0.735 + crease + heap * (1 - over) - 0.34 * over ** 2 - tuck, z)

    sheet(prop, quilt, 24, 14, "wool_red", (0,), "quilt", both=False)
    sheet(prop, quilt, 16, 7, "wool_red", (1,), "quilt", both=False)
    prop.box((0, 0.7, -0.38), (w - 0.08, 0.1, d - 0.98), "wool_red", lods=(2,), name="quilt")
    for side, turn in ((-1, 0.0), (1, 0.05)):
        centre = (side * 0.41, 0.70, pz - 0.29 - turn)
        puffed(prop, centre, (0.68, 0.17, 0.42), "linen", (10, 7), (0,), "pillow", sag=0.4 if side > 0 else 0.1)
        puffed(prop, centre, (0.68, 0.17, 0.42), "linen", (5, 3), (1,), "pillow")
    prop.box((0, 0.74, pz - 0.29), (1.5, 0.14, 0.4), "linen", lods=(2,), name="pillows")
    prop.collide((0, 0.4, 0), (w / 2, 0.4, d / 2))
    prop.collide((0, 1.2, pz), (w / 2, 0.42, 0.05))
    for x in (-px, px):
        prop.collide((x, 1.65, -pz), (0.05, 0.85, 0.05))


def oval(prop, material, lods, centre, radii, tilt, sides, name, inner=None, lift=0.0):
    """A flat oval (or an oval ring down to `inner` radii), its face towards -Z, leaning back by `tilt` degrees."""
    c, s = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
    part = shape.part(prop, material, lods, name)

    def at(r, k):
        a = 2 * math.pi * k / sides
        x, y = r[0] * math.cos(a), r[1] * math.sin(a)
        return (centre[0] + x, centre[1] + y * c + lift * s, centre[2] + y * s - lift * c)

    for facing in (-1, 1):
        n = (0, facing * -s, facing * c)
        if inner:
            for k in range(sides):
                shape.face(part, [at(radii, k), at(radii, k + 1), at(inner, k + 1), at(inner, k)], n, [(0, k), (0, k + 1), (0.1, k + 1), (0.1, k)])
        else:
            points = [at(radii, k) for k in range(sides)]
            shape.face(part, points, n, [(p[0], p[1]) for p in points])


def dressing_table(prop, size, mirror):
    """A small table of drawers on turned legs; on it a mirror on two arms, dim with age, a brush and two flasks."""
    w, h, d = size
    near = (0, 1)
    for x in (-w / 2 + 0.05, w / 2 - 0.05):
        for z in (-d / 2 + 0.05, d / 2 - 0.05):
            prop.lathe([(0.016, 0.0), (0.024, 0.05), (0.016, 0.1), (0.026, 0.42), (0.034, 0.5), (0.034, h - 0.16)], 9, WOOD, centre=(x, 0, z), lods=(0,), name="leg", smooth=True, caps=(True, False))
            prop.box((x, (h - 0.16) / 2, z), (0.045, h - 0.16, 0.045), WOOD, grain="y", lods=(1,), name="leg")
    prop.box((0, h - 0.105, 0.005), (w - 0.04, 0.16, d - 0.05), WOOD, grain="x", lods=near, name="case")
    prop.box((0, h - 0.0125, 0), (w, 0.025, d), WOOD, grain="x", lods=near, name="top")
    for n in range(3):
        x = (n - 1) * (w - 0.08) / 3
        prop.box((x, h - 0.105, -d / 2 + 0.024), ((w - 0.08) / 3 - 0.02, 0.12, 0.016), WOOD, grain="x", lods=near, name="drawer")
        prop.box((x, h - 0.105, -d / 2 + 0.012), (0.07, 0.014, 0.014), "brass", lods=(0,), name="handle")
    z, y = d / 2 - 0.13, h + 0.05 + mirror / 2
    radii = (mirror * 0.36, mirror / 2)
    prop.box((0, h + 0.02, z), (0.52, 0.04, 0.16), WOOD, grain="x", lods=near, name="mirror foot")
    for side in (-1, 1):
        prop.lathe([(0.014, h + 0.04), (0.02, h + 0.1), (0.012, h + 0.16), (0.013, y + 0.02), (0.02, y + 0.05), (0.006, y + 0.09)], 8, WOOD, centre=(side * (radii[0] + 0.04), 0, z), lods=(0,), name="arm", smooth=True, caps=(True, True))
        prop.box((side * (radii[0] + 0.04), h + 0.2, z), (0.024, 0.34, 0.024), WOOD, grain="y", lods=(1,), name="arm")
    for lod, sides in ((0, 28), (1, 12)):
        oval(prop, "mirror", (lod,), (0, y, z), radii, 8.0, sides, "glass", lift=0.004)
        oval(prop, "brass", (lod,), (0, y, z), (radii[0] + 0.022, radii[1] + 0.022), 8.0, sides, "frame", inner=(radii[0] - 0.006, radii[1] - 0.006), lift=0.012)
        oval(prop, WOOD, (lod,), (0, y, z), (radii[0] + 0.02, radii[1] + 0.02), 8.0, sides, "back", lift=-0.004)
    # What lies before it.
    prop.lathe([(0.028, h), (0.034, h + 0.03), (0.02, h + 0.07), (0.009, h + 0.085), (0.012, h + 0.11)], 10, "glass_green", centre=(0.4, 0, 0.02), lods=(0,), name="flask", smooth=True, caps=(True, True))
    prop.lathe([(0.022, h), (0.024, h + 0.05), (0.008, h + 0.06), (0.01, h + 0.08)], 10, "glass_brown", centre=(0.48, 0, -0.05), lods=(0,), name="flask", smooth=True, caps=(True, True))
    prop.box((-0.36, h + 0.012, -0.08), (0.2, 0.014, 0.05), WOOD, rotate=(0, 24, 0), grain="x", lods=(0,), name="brush")
    prop.box((-0.33, h + 0.024, -0.093), (0.12, 0.022, 0.042), "straw", rotate=(0, 24, 0), grain="x", lods=(0,), name="bristles")
    prop.box((0, h / 2, 0), (w, h, d), WOOD, lods=(2,), name="mass")
    prop.box((0, y, z), (radii[0] * 2, mirror, 0.03), "mirror", lods=(2,), name="mirror")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def washstand(prop, size):
    """An open stand: a basin let into its top, the ewer beside it, a splashboard behind, a towel over the rail at its side."""
    w, h, d = size
    near = (0, 1)
    for x in (-w / 2 + 0.035, w / 2 - 0.035):
        for z in (-d / 2 + 0.035, d / 2 - 0.035):
            prop.box((x, (h - 0.03) / 2, z), (0.045, h - 0.03, 0.045), "wood_dark", grain="y", lods=near, name="leg")
    prop.box((0, 0.2, 0), (w - 0.03, 0.025, d - 0.03), "wood_dark", grain="x", lods=near, name="shelf")
    prop.box((0, h - 0.08, 0), (w - 0.05, 0.1, d - 0.05), "wood_dark", grain="x", lods=near, name="apron")
    prop.box((0, h - 0.015, 0), (w, 0.03, d), "wood_dark", grain="x", lods=near, name="top")
    prop.box((0, h + 0.1, d / 2 - 0.012), (w, 0.2, 0.024), "wood_dark", grain="x", lods=near, name="splashboard")
    bowl = [(0.07, h), (0.13, h + 0.03), (0.175, h + 0.1), (0.19, h + 0.115)]
    for lod, sides in ((0, 20), (1, 10)):
        prop.lathe(bowl, sides, "faience", centre=(-0.14, 0, -0.01), lods=(lod,), name="basin", smooth=True)
        prop.lathe([(0.07, h + 0.02), (0.12, h + 0.035), (0.165, h + 0.1), (0.19, h + 0.115)], sides, "faience", centre=(-0.14, 0, -0.01), lods=(lod,), name="basin", smooth=True, inside=True, caps=(True, False))
        prop.lathe([(0.13, h + 0.05), (0.145, h + 0.072)], sides, "water", centre=(-0.14, 0, -0.01), lods=(lod,), name="water", caps=(False, True))
        prop.lathe([(0.05, h), (0.055, h + 0.015), (0.09, h + 0.09), (0.085, h + 0.16), (0.045, h + 0.24), (0.06, h + 0.3)], sides * 4 // 5, "faience", centre=(0.23, 0, 0.03), lods=(lod,), name="ewer", smooth=True, caps=(True, False))
        prop.lathe([(0.03, h + 0.22), (0.042, h + 0.24), (0.057, h + 0.3), (0.06, h + 0.3)], sides * 4 // 5, "faience", centre=(0.23, 0, 0.03), lods=(lod,), name="ewer", smooth=True, inside=True, caps=(True, False))
    shape.rod(prop, [(0.285, h + 0.29, 0.03), (0.345, h + 0.27, 0.03), (0.35, h + 0.17, 0.03), (0.31, h + 0.1, 0.03)], [0.009] * 4, 6, "faience", (0,), "handle")
    prop.lathe([(0.12, 0.2125), (0.14, 0.24), (0.15, 0.42), (0.13, 0.44)], 12, "copper", centre=(0.12, 0, 0), lods=(0,), name="slop pail", smooth=True, caps=(True, True))
    # The towel over the rail at the side.
    rail = w / 2 + 0.05
    prop.box((rail, h - 0.1, 0), (0.018, 0.018, d - 0.04), "wood_dark", grain="z", lods=near, name="rail")
    for z in (-d / 2 + 0.05, d / 2 - 0.05):
        prop.box((w / 2 + 0.02, h - 0.1, z), (0.07, 0.016, 0.016), "wood_dark", grain="x", lods=(0,), name="rail")
    hung(prop, lambda s: (rail, -0.13 + 0.25 * s), (1, 0), h - 0.09, (0.42, 0.3), "linen", 0.012, (0, 1))
    prop.box((0, h / 2, 0), (w, h, d), "wood_dark", lods=(2,), name="mass")
    prop.lathe([(0.08, h), (0.19, h + 0.115)], 7, "faience", centre=(-0.14, 0, 0), lods=(2,), name="basin", caps=(True, True))
    prop.box((0.23, h + 0.15, 0.03), (0.14, 0.3, 0.14), "faience", lods=(2,), name="ewer")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def hung(prop, line, out, top, falls, material, soft, lods):
    """Cloth hung over a rail: `line(s)` runs along the rail (x, z), `falls` are its lengths on either side, `out` the way
    square to the rail."""
    over = 0.014  # the bend's radius over the rail

    def at(s, t, soft):
        x, z = line(s)
        side = 1.0 if t < 0.5 else -1.0
        fall = falls[0] if t < 0.5 else falls[1]
        hang = abs(1.0 - 2.0 * t)  # 0 on the rail, 1 at the hem
        down = hang * fall
        bend = min(1.0, down / over)
        wave = soft * hang * math.sin(2 * math.pi * 2.5 * s + side)
        off = side * over * math.sqrt(1.0 - (1.0 - bend) ** 2) + side * 0.012 * hang + wave
        return (x + out[0] * off, top + over - down + 0.01 * hang * math.sin(7 * s + side), z + out[1] * off)

    for lod, grid in ((0, (12, 12)), (1, (5, 6))):
        if lod in lods:
            folds = 0.0 if lod else soft  # too few points for them far away
            sheet(prop, lambda s, t, folds=folds: at(s, t, folds), *grid, material, (lod,), "washing")


def clothes_horse(prop, leaf, height, fold):
    """Two light frames of rails, hinged and stood in a shallow angle, hung with sheets and stockings: a crouching thief is
    out of sight behind it."""
    run = leaf * math.cos(math.radians(fold))
    for n, side in enumerate((-1, 1)):
        turn = side * fold
        a = math.radians(turn)
        c, s = math.cos(a), math.sin(a)
        mid = (side * run / 2, 0.0)

        def at(along, mid=mid, c=c, s=s):
            return (mid[0] + along * c, mid[1] - along * s)

        for end in (-1, 1):
            x, z = at(end * (leaf / 2 - 0.016))
            prop.box((x, height / 2, z), (0.032, height, 0.026), "wood", rotate=(0, turn, 0), grain="y", lods=(0, 1), name="post")
        for y in (0.22, height * 0.55, height - 0.04):
            x, z = at(0.0)
            prop.box((x, y, z), (leaf - 0.05, 0.024, 0.02), "wood", rotate=(0, turn, 0), grain="x", lods=(0, 1), name="rail")
        out = (-s, -c)
        if n == 0:
            hung(prop, lambda q, at=at: at(-0.44 + 0.86 * q), out, height - 0.02, (1.12, 0.8), "linen", 0.022, (0, 1))
        else:
            hung(prop, lambda q, at=at: at(-0.42 + 0.5 * q), out, height - 0.02, (0.95, 0.6), "linen", 0.018, (0, 1))
            hung(prop, lambda q, at=at: at(0.15 + 0.13 * q), out, height - 0.02, (0.6, 0.55), "wool_grey", 0.006, (0,))
            hung(prop, lambda q, at=at: at(0.32 + 0.12 * q), out, height - 0.02, (0.57, 0.5), "wool_grey", 0.006, (0,))
        x, z = at(0.0)
        prop.box((x, height / 2 + 0.1, z), (leaf - 0.1, height - 0.2, 0.05), "linen", rotate=(0, turn, 0), lods=(2,), name="washing")
    prop.collide((0, height / 2, 0), (run, height / 2, 0.14))


KINDS = {"four_poster": four_poster, "dressing_table": dressing_table, "washstand": washstand, "clothes_horse": clothes_horse}


def build(prop, kind, **parameters):
    KINDS[kind](prop, **parameters)
