"""The tavern hall's timber and what hangs and stands in it (Tools/BuildDemoProject.py, `tavern_shell`): the floor of
single wide boards, the ceiling's boards, the great beams with their joists, corbels and knee braces, the dresser full of
crockery behind the bar, a pole of hams, onions and herbs under the beams, a pot over the fire. The hall's sizes are
taproom_stone's. Seen from inside only: boards have no backs."""

import math

from propgen import shape

from . import taproom_stone

FAMILY = "taproom"
BUDGET = "hero"
SHARED = True
KIT = ("shape.py",)
PIVOT = "floor"
VARIANTS = {
    "floor": {"kind": "floor"},
    "ceiling": {"kind": "ceiling"},
    "beams": {"kind": "beams"},
    "dresser": {"kind": "dresser", "size": (1.8, 2.15, 0.34)},
    "larder": {"kind": "rack", "length": 1.76, "hung": "hosohbso"},
    "herbs": {"kind": "rack", "length": 1.3, "hung": "bobbob"},
    "pot": {"kind": "pot"},
}

OAK = "beam_oak"
BOARD = 0.24                    # a floorboard's width
BEAMS = (-3.0, -1.0, 1.0, 3.0)  # the great beams' places along z
CORBEL = 2.72                   # the corbels' undersides
BASE = taproom_stone.FIREBOX[1] + 0.015  # the mantel's underside: the beams' model stands on this height
BEAM = (0.27, 0.3, 3.5)         # a beam's width, height and underside
RACK_DROP = 0.62                # the pole over the longest thing's foot, about


def build(prop, kind, **parameters):
    {"floor": floor, "ceiling": ceiling, "beams": beams, "dresser": dresser, "rack": rack, "pot": pot}[kind](prop, **parameters)
    if not prop.collision:
        prop.collide((0, 0, 0), (0.1, 0.01, 0.1))


# ------------------------------------------------------------------------------------------------ boards and beams

def floor(prop):
    """Boards along z, laid end to end, each a hair higher or lower and with its own piece of the grain; dark gaps."""
    hx, hz = taproom_stone.HALF
    hx, hz = hx + 0.12, hz + 0.3  # under the walls and out to the door's leaf
    boards(prop, hx, hz, "floor_oak", up=True)
    prop.box((0, -0.03, 0), (2 * hx, 0.01, 2 * hz), "pitch", lods=(0, 1), name="dark")


def ceiling(prop):
    hx, hz = taproom_stone.HALF
    boards(prop, hx + 0.12, hz + 0.12, OAK, up=False)


def boards(prop, hx, hz, material, up, at=(0.0, 0.0, 0.0)):
    """`up`: a floor's boards along z, seen from above; else a ceiling's, along x, seen from below; their faces about `at`."""
    r = prop.random
    across, along = (hx, hz) if up else (hz, hx)
    repeat = prop.materials[material]["metres_per_repeat"]
    count = round(2 * across / BOARD)
    wide = 2 * across / count
    sign = 1.0 if up else -1.0

    ax, ay, az = at

    def put(target, c0, c1, l0, l1, y0, y1, index, start, down):
        turn = (lambda c, l, y: (c, y, l)) if up else (lambda c, l, y: (l, y, c))
        place = (lambda c, l, y: (c + ax, y + ay, l + az)) if up else (lambda c, l, y: (l + ax, y + ay, c + az))
        u0, u1 = index / 8, (index + 1) / 8
        v = lambda l: (l + start) / repeat
        shape.face(target, [place(c0, l0, y0), place(c1, l0, y1), place(c1, l1, y1), place(c0, l1, y0)], (0, sign, 0),
                   [(u0, v(l0)), (u1, v(l0)), (u1, v(l1)), (u0, v(l1))])
        if down:
            for c, y, side in ((c0, y0, -1), (c1, y1, 1)):
                low = y - sign * down
                shape.face(target, [place(c, l0, y), place(c, l1, y), place(c, l1, low), place(c, l0, low)], turn(side, 0, 0),
                           [(u0, v(l0)), (u0, v(l1)), (u0 + 0.02, v(l1)), (u0 + 0.02, v(l0))])
            for l, side in ((l0, -1), (l1, 1)):
                shape.face(target, [place(c0, l, y0), place(c1, l, y1), place(c1, l, y1 - sign * down), place(c0, l, y0 - sign * down)],
                           turn(0, side, 0), [(u0, 0), (u1, 0), (u1, 0.02), (u0, 0.02)])

    fine, mid, far = (shape.part(prop, material, (lod,), "boards") for lod in range(3))
    for n in range(count):
        c0, c1 = -across + n * wide, -across + (n + 1) * wide
        at, end = -along, r.uniform(0.9, 3.0)
        while at < along:
            stop = min(along, at + end)
            stop = along if along - stop < 0.6 else stop
            index, start = r.randrange(8), r.uniform(0, 4)
            lift, tilt = r.uniform(-0.005, 0.0), r.uniform(-0.003, 0.003)
            gap = r.uniform(0.002, 0.006)
            y0, y1 = (min(0.0, lift + tilt), min(0.0, lift - tilt)) if up else (-min(0.0, lift + tilt), -min(0.0, lift - tilt))
            put(fine, c0 + gap / 2, c1 - gap / 2, at + 0.0015, stop - 0.0015, y0, y1, index, start, 0.02)
            put(mid, c0, c1, at, stop, 0.0, 0.0, index, start, 0.0)
            at, end = stop, r.uniform(1.8, 3.4)
        if n % 2 == 0:
            put(far, c0, min(across, c1 + wide), -along, along, 0.0, 0.0, n // 2 % 8, 0.0, 0.0)


def timber(prop, a, b, width, height, lods, pieces=1, chamfer=0.03, wobble=0.0, material=OAK, name="timber"):
    """A hewn beam from a to b (the middles of its ends), its edges broken by an axe: `wobble` metres out of true."""
    r = prop.random
    target = shape.part(prop, material, lods, name)
    repeat = prop.materials[material]["metres_per_repeat"]
    run = shape.normalize(shape.sub(b, a))
    side = shape.normalize(shape.cross(run, (0, 1, 0)))
    top = shape.cross(side, run)
    w, h, c = width / 2, height / 2, chamfer
    ring = [(-w, -h), (w, -h), (w, h), (-w, h)] if not c else \
        [(-w + c, -h), (w - c, -h), (w, -h + c), (w, h - c), (w - c, h), (-w + c, h), (-w, h - c), (-w, -h + c)]
    length = math.dist(a, b)
    rows = []
    for n in range(pieces + 1):
        t = n / pieces
        sway = [r.uniform(-wobble, wobble) if 0 < n < pieces else 0.0 for _ in range(2)]
        row = []
        for s, u in ring:
            s, u = s + sway[0] + r.uniform(-wobble, wobble) * 0.6, u + sway[1] + r.uniform(-wobble, wobble) * 0.6
            row.append(tuple(a[i] + (b[i] - a[i]) * t + side[i] * s + top[i] * u for i in range(3)))
        rows.append(row)
    start = r.uniform(0, 4)
    around = [math.dist(ring[k], ring[(k + 1) % len(ring)]) for k in range(len(ring))]
    for k in range(len(ring)):
        index, m = r.randrange(8), (k + 1) % len(ring)
        u0, u1 = (index + 0.12) / 8, (index + 0.12 + 0.76 * min(1.0, around[k] / 0.25)) / 8
        middle = [(ring[k][i] + ring[m][i]) / 2 for i in range(2)]
        out = tuple(side[i] * middle[0] / w + top[i] * middle[1] / h for i in range(3))
        for n in range(pieces):
            v0, v1 = (start + length * n / pieces) / repeat, (start + length * (n + 1) / pieces) / repeat
            # Two triangles: a hewn face is not flat.
            four = [(rows[n][k], (u0, v0)), (rows[n][m], (u1, v0)), (rows[n + 1][m], (u1, v1)), (rows[n + 1][k], (u0, v1))]
            for tri in ((0, 1, 2), (0, 2, 3)):
                shape.face(target, [four[i][0] for i in tri], out, [four[i][1] for i in tri])
    for row, out in ((rows[0], shape.scale(run, -1.0)), (rows[-1], run)):
        shape.face(target, row, out, [(s * 0.3, u * 0.3) for s, u in ring])
    return target


def beams(prop):
    """The great beams across the hall on corbels and knee braces, joists over them, a plate along the long walls; the
    hearth's mantel and the windows' lintels, of the same oak."""
    hx, hz = taproom_stone.HALF
    width, height, under = BEAM
    y, foot = under + height / 2 - BASE, CORBEL - BASE
    top = taproom_stone.CEILING - BASE
    for z in BEAMS:
        for lods, pieces, chamfer in (((0,), 14, 0.035), ((1,), 5, 0.035), ((2,), 1, 0.0)):
            timber(prop, (-hx - 0.05, y, z), (hx + 0.05, y, z), width, height, lods, pieces, chamfer, 0.012 if lods == (0,) else 0.0, name="beam")
        for side in (-1, 1):
            wall = side * hx
            for lods, pieces in (((0,), 3), ((1,), 1)):
                timber(prop, (wall - side * 0.075, foot + 0.2, z), (wall - side * 0.075, y - height / 2, z), 0.2, 0.15, lods, pieces, 0.02, 0.006, name="post")
                timber(prop, (wall - side * 0.1, foot + 0.24, z), (wall - side * 0.66, y - height / 2 + 0.05, z), 0.15, 0.17, lods, pieces, 0.02, 0.006, name="brace")
            prop.box((wall - side * 0.08, foot + 0.13, z), (0.18, 0.14, 0.26), "hearth_stone", lods=(0, 1), name="corbel")
            prop.box((wall - side * 0.055, foot + 0.03, z), (0.13, 0.06, 0.2), "hearth_stone", lods=(0, 1), name="corbel")
            # The brace's peg.
            prop.box((wall - side * 0.36, foot + 0.5, z), (0.024, 0.024, 0.18), OAK, rotate=(0, 0, 45), lods=(0,), name="peg")
    # The mantel, a beam on the hearth's jambs, and its shelf.
    shelf = taproom_stone.MANTEL - BASE
    for lods, pieces, wobble in (((0,), 6, 0.007), ((1,), 1, 0.0), ((2,), 1, 0.0)):
        timber(prop, (-1.13, (shelf - 0.05) / 2, -hz + 0.36), (1.13, (shelf - 0.05) / 2, -hz + 0.36), 0.72, shelf - 0.05, lods, pieces, 0.022 if pieces > 1 else 0.0, wobble, name="mantel")
    for n in range(3):
        prop.box((0, shelf - 0.025, -hz + 0.14 + 0.28 * n), (2.36, 0.05, 0.276), OAK, grain="x", board=True, lods=(0, 1), name="shelf")
    for wall, side in (("north", -1), ("south", 1)):
        for x in taproom_stone.WINDOWS[wall]:
            w, h, sill = taproom_stone.WINDOW
            at = sill + h + 0.09 - BASE
            for lods, pieces in (((0,), 4), ((1, 2), 1)):
                timber(prop, (x - w / 2 - 0.26, at, side * (hz + 0.08)), (x + w / 2 + 0.26, at, side * (hz + 0.08)), 0.3, 0.19, lods, pieces, 0.02 if pieces > 1 else 0.0,
                       0.008 if pieces > 1 else 0.0, name="lintel")
    count = 17
    for n in range(count):
        x = -hx + 0.3 + (2 * hx - 0.6) * n / (count - 1)
        for lods, chamfer in (((0,), 0.016), ((1,), 0.0)):
            timber(prop, (x, top - 0.065, -hz), (x, top - 0.065, hz), 0.11, 0.13, lods, 3 if chamfer else 1, chamfer, 0.005 if chamfer else 0.0, name="joist")
        if n % 2 == 0:
            timber(prop, (x, top - 0.065, -hz), (x, top - 0.065, hz), 0.11, 0.13, (2,), 1, 0.0, name="joist")
    for side in (-1, 1):
        timber(prop, (-hx, top - 0.21, side * (hz - 0.07)), (hx, top - 0.21, side * (hz - 0.07)), 0.15, 0.17, (0, 1), 1, 0.02, name="plate")


# ------------------------------------------------------------------------------------------------ the dresser

JUG = [(0.05, 0.0), (0.078, 0.05), (0.082, 0.11), (0.05, 0.17), (0.044, 0.2), (0.052, 0.215)]
MUG = [(0.038, 0.0), (0.042, 0.05), (0.04, 0.1)]
BOTTLE = [(0.038, 0.0), (0.04, 0.14), (0.016, 0.19), (0.014, 0.25), (0.018, 0.26)]
FLASK = [(0.05, 0.0), (0.062, 0.05), (0.05, 0.11), (0.016, 0.15), (0.015, 0.2)]
BOWL = [(0.04, 0.0), (0.085, 0.055), (0.092, 0.075)]
CROCK = [(0.06, 0.0), (0.085, 0.06), (0.088, 0.15), (0.066, 0.21), (0.07, 0.225)]
KINDS = {"jug": (JUG, ("clay", "glaze")), "mug": (MUG, ("clay", "pewter")), "bottle": (BOTTLE, ("glass_green", "glass_brown")),
         "flask": (FLASK, ("glass_green", "glass_brown")), "bowl": (BOWL, ("clay", "glaze")), "crock": (CROCK, ("clay", "glaze"))}


def vessel(prop, kind, x, y, z):
    r = prop.random
    profile, materials = KINDS[kind]
    material, size = r.choice(materials), r.uniform(0.92, 1.08)
    profile = [(a * size, b * size) for a, b in profile]
    prop.lathe(profile, 10, material, centre=(x, y, z), lods=(0,), name=kind, smooth=True, caps=(False, kind != "bowl"), phase=r.uniform(0, 1))
    if kind == "bowl":
        prop.lathe([(a * 0.93, b + 0.004) for a, b in profile], 10, material, centre=(x, y, z), lods=(0,), name=kind, smooth=True, inside=True, caps=(True, False))
    if kind in ("jug", "mug"):
        a = r.uniform(-0.6, 0.6)
        reach, h = profile[1][0], profile[-1][1]
        path = [(x + math.cos(a) * d, y + v, z - math.sin(a) * d) for d, v in ((reach * 0.9, h * 0.86), (reach + 0.034, h * 0.74), (reach + 0.03, h * 0.42), (reach * 0.95, h * 0.24))]
        shape.rod(prop, path, [0.006] * 4, 4, material, (0,), "handle")
    prop.lathe([profile[0], profile[len(profile) // 2], profile[-1]], 5, material, centre=(x, y, z), lods=(1,), name=kind, smooth=True, caps=(False, True))
    return profile[-1][1]


def dresser(prop, size):
    """Against the wall behind the bar (its back at +z): a cupboard, over it boards of jugs, bottles, bowls and pewter."""
    w, h, d = size
    r = prop.random
    back, base = d / 2, 0.86
    prop.box((0, base / 2 - 0.02, 0), (w - 0.03, base - 0.04, d - 0.03), OAK, grain="y", lods=(0, 1), name="cupboard")
    prop.box((0, base - 0.02, 0), (w + 0.03, 0.045, d + 0.02), OAK, grain="x", board=True, lods=(0, 1), name="top")
    for n in range(4):
        x = -w / 2 + w / 4 * (n + 0.5)
        prop.box((x, base / 2, -back + 0.006), (w / 4 - 0.02, base - 0.16, 0.024), OAK, grain="y", lods=(0,), name="door")
        prop.box((x + (0.16 if n % 2 == 0 else -0.16), base * 0.56, -back - 0.012), (0.02, 0.05, 0.014), "iron", lods=(0,), name="latch")
    deep = d - 0.1
    middle = back - deep / 2
    for x in (-w / 2 + 0.025, 0, w / 2 - 0.025):
        prop.box((x, (base + h) / 2, middle), (0.05, h - base, deep), OAK, grain="y", board=True, lods=(0, 1), name="upright")
    prop.box((0, (base + h) / 2, back - 0.008), (w - 0.02, h - base, 0.016), OAK, grain="y", lods=(0, 1), name="back")
    prop.box((0, h - 0.02, middle - 0.01), (w + 0.06, 0.05, deep + 0.05), OAK, grain="x", board=True, lods=(0, 1), name="cornice")
    levels = (base + 0.005, 1.26, 1.62, 1.96)
    rows = (("crock", "jug", "crock", "bowl"), ("jug", "mug", "mug", "bowl"), ("bottle", "flask", "bottle", "bottle"))
    for n, (y, kinds) in enumerate(zip(levels, rows)):
        if n:
            prop.box((0, y - 0.013, middle), (w - 0.03, 0.026, deep), OAK, grain="x", board=True, lods=(0, 1), name="shelf")
        for bay in (-1, 1):
            x, stop = (-w / 2 + 0.14, -0.1) if bay < 0 else (0.12, w / 2 - 0.12)
            while x < stop:
                if r.random() < 0.14:  # a gap: one is out on the tables
                    x += 0.12
                    continue
                kind = r.choice(kinds)
                vessel(prop, kind, x, y, middle + r.uniform(-0.025, 0.03))
                x += {"mug": 0.115, "bottle": 0.105, "flask": 0.15}.get(kind, 0.2) + r.uniform(0.0, 0.03)
    # Pewter plates standing on the top board against the wall's side.
    for n, x in enumerate((-0.66, -0.4, 0.3, 0.6)):
        prop.lathe([(0.06, 0.0), (0.105, 0.012), (0.108, 0.016)], 14, "pewter", centre=(x, h + 0.105, back - 0.075), rotate=(-76, 0, 0), lods=(0,), name="plate",
                   smooth=True, caps=(True, False))
        prop.lathe([(0.02, 0.0), (0.06, 0.004), (0.108, 0.016)], 14, "pewter", centre=(x, h + 0.105, back - 0.075), rotate=(-76, 0, 0), lods=(0,), name="plate",
                   smooth=True, inside=True, caps=(True, False))
    prop.box((0, base / 2, 0), (w, base, d), OAK, grain="y", lods=(2,), name="mass")
    prop.box((0, (base + h) / 2, middle), (w, h - base, deep), OAK, grain="x", lods=(2,), name="mass")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


# ------------------------------------------------------------------------------------------------ hung from the beams

def rack(prop, length, hung):
    """An iron pole along x between two beams' hooks, and what hangs from it: h a ham, s sausages, o onions, b a bunch of herbs."""
    r = prop.random
    y = RACK_DROP
    shape.rod(prop, [(-length / 2, y, 0), (length / 2, y, 0)], [0.011, 0.011], 6, "iron", (0,), "pole")
    prop.box((0, y, 0), (length, 0.02, 0.02), "iron", lods=(1, 2), name="pole")
    for x in (-length / 2 + 0.04, length / 2 - 0.04):
        shape.rod(prop, [(x, y - 0.014, 0), (x, y + 0.3, 0)], [0.006, 0.006], 5, "iron", (0,), "hanger")
        prop.box((x, y + 0.15, 0), (0.012, 0.3, 0.012), "iron", lods=(1,), name="hanger")
    step = (length - 0.24) / (len(hung) - 1)
    for n, kind in enumerate(hung):
        x, z = -length / 2 + 0.12 + step * n, r.uniform(-0.012, 0.012)
        {"h": ham, "s": sausages, "o": onions, "b": bunch}[kind](prop, x, y, z)
    # What hangs lowest is the base; the scene hangs the model by its top (its bounds).
    low = prop.bounds(0)[0][1]
    for part in prop.parts:
        for face in part.faces:
            face.points = [(px, max(0.0, py - low), pz) for px, py, pz in face.points]


def string(prop, x, y0, y1, z):
    shape.rod(prop, [(x, y0, z), (x, y1, z)], [0.003, 0.003], 3, "cord", (0,), "string")


def ham(prop, x, y, z):
    turn = prop.random.uniform(0, 3)
    profile = [(0.02, 0.0), (0.075, 0.035), (0.1, 0.11), (0.092, 0.19), (0.05, 0.28), (0.024, 0.34), (0.03, 0.37)]
    low = y - RACK_DROP + 0.1
    prop.lathe(profile, 10, "roast", centre=(x, low, z), lods=(0,), name="ham", smooth=True, caps=(True, True), phase=turn)
    prop.lathe([profile[0], profile[2], profile[4], profile[-1]], 5, "roast", centre=(x, low, z), lods=(1, 2), name="ham", smooth=True, caps=(True, True))
    string(prop, x, low + 0.36, y, z)


def sausages(prop, x, y, z):
    """Two strings of sausages over the pole, link after link."""
    for drop, dx, dz in ((5, -0.022, 0.016), (4, 0.024, -0.016)):
        for n in range(drop):
            low = y - 0.012 - 0.085 * (n + 1)
            lean = 0.008 if n % 2 else -0.008
            prop.lathe([(0.004, 0.0), (0.016, 0.012), (0.018, 0.042), (0.015, 0.072), (0.004, 0.085)], 7, "roast", centre=(x + dx + lean, low, z + dz),
                       lods=(0,), name="sausage", smooth=True)
    prop.box((x, y - 0.2, z), (0.08, 0.4, 0.05), "roast", lods=(1,), name="sausage")


def onions(prop, x, y, z):
    r = prop.random
    string(prop, x, y - 0.46, y, z)
    for n in range(7):
        a, low = n * 2.4 + r.uniform(-0.3, 0.3), y - 0.5 + n * 0.055
        size = r.uniform(0.9, 1.1)
        prop.lathe([(0.012, 0.0), (0.036 * size, 0.018), (0.034 * size, 0.042), (0.008, 0.062)], 7, "onion", lods=(0,), name="onion", smooth=True,
                   centre=(x + math.cos(a) * 0.036, low, z + math.sin(a) * 0.036), caps=(True, False))
    prop.lathe([(0.03, -0.5), (0.065, -0.4), (0.05, -0.13)], 5, "onion", centre=(x, y, z), lods=(1,), name="onions", smooth=True, caps=(True, True))


def bunch(prop, x, y, z):
    """Stems tied at the top, spreading downwards: thin blades of leaves, no two the same."""
    r = prop.random
    long = r.uniform(0.3, 0.42)
    string(prop, x, y - 0.06, y, z)
    target = shape.part(prop, "herbs", (0,), "leaves")
    for n in range(22):
        a, spread, reach = r.uniform(0, 2 * math.pi), r.uniform(0.01, 0.085), long * r.uniform(0.72, 1.0)
        top = (x, y - 0.05, z)
        tip = (x + math.cos(a) * spread, y - 0.05 - reach, z + math.sin(a) * spread)
        b = r.uniform(0, math.pi)
        half = (math.cos(b) * 0.012, 0.0, math.sin(b) * 0.012)
        middle = tuple(top[i] + (tip[i] - top[i]) * 0.66 for i in range(3))
        points = [top, shape.sub(middle, half), tip, shape.add(middle, half)]
        normal = shape.normalize(shape.cross(shape.sub(points[1], points[0]), shape.sub(points[2], points[0])))
        for sign in (1, -1):
            shape.face(target, points, shape.scale(normal, sign), [(0, 0), (0, 0.5), (0.5, 1), (1, 0.5)])
    prop.lathe([(0.07, -0.05 - long), (0.05, -0.05 - long * 0.5), (0.008, -0.05)], 5, "herbs", centre=(x, y, z), lods=(1, 2), name="leaves", smooth=True,
               caps=(True, False))


def pot(prop):
    """A soup pot on a hook from an iron bar across the hearth's mouth, a ladle beside it. The bar lies in the jambs."""
    bar = 0.5
    for lods, sides in (((0,), 16), ((1,), 9), ((2,), 6)):
        prop.lathe([(0.05, 0.0), (0.13, 0.03), (0.165, 0.1), (0.15, 0.18), (0.135, 0.2), (0.155, 0.215)], sides, "cast_iron", centre=(0, 0, 0), lods=lods, name="pot",
                   smooth=True, caps=(True, False))
        prop.lathe([(0.02, 0.17), (0.14, 0.172)], sides, "charred", centre=(0, 0, 0), lods=lods, name="soup", inside=False)
    handle = [(0.15 * math.cos(math.pi * n / 8), 0.2 + 0.15 * math.sin(math.pi * n / 8), 0) for n in range(9)]
    shape.rod(prop, handle, [0.006] * 9, 5, "cast_iron", (0, 1), "handle")
    shape.rod(prop, [(0, 0.345, 0), (0, bar, 0)], [0.007, 0.007], 5, "cast_iron", (0, 1), "hook")
    shape.rod(prop, [(-0.68, bar, 0), (0.68, bar, 0)], [0.014, 0.014], 6, "cast_iron", (0, 1), "bar")
    prop.box((0, bar, 0), (1.36, 0.024, 0.024), "cast_iron", lods=(2,), name="bar")
    for x, drop in ((0.36, 0.34), (0.43, 0.28)):
        shape.rod(prop, [(x, bar, 0.018), (x, bar - drop, 0.018)], [0.005, 0.005], 4, "cast_iron", (0,), "ladle")
        prop.lathe([(0.012, 0.0), (0.032, 0.02), (0.036, 0.035)], 8, "cast_iron", centre=(x, bar - drop - 0.03, 0.018), lods=(0,), name="ladle", smooth=True, caps=(True, False))
