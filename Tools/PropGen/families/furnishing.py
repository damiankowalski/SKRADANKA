"""The manor's own furniture and fittings: cased pieces with panelled doors and drawers (sideboard, cabinet, wardrobe, desk,
the kitchen's work table), the feast's long table under its cloth, a settee, a bath, the kitchen's hearth and the drawing
room's fireplace (their fires are the scene's own), a chandelier and a coat stand. The front of a piece faces -Z, its back
stands at +Z against the wall."""

import math

from propgen import shape

FAMILY = "furnishing"
BUDGET = "big"
KIT = ("shape.py",)
VARIANTS = {
    "sideboard": {"kind": "case", "size": (4.0, 1.0, 0.6), "doors": 6, "drawers": 1, "material": "wood_ebony"},
    "cabinet": {"kind": "case", "size": (2.0, 1.8, 0.6), "doors": 3, "drawers": 1, "material": "wood_ebony"},
    "wardrobe": {"kind": "case", "size": (2.0, 2.2, 0.8), "doors": 2, "drawers": 1, "material": "wood_ebony"},
    "desk": {"kind": "case", "size": (2.0, 0.8, 1.0), "doors": 4, "drawers": 1, "material": "wood_ebony"},
    "nightstand": {"kind": "case", "size": (0.6, 0.6, 0.6), "doors": 1, "drawers": 1, "material": "wood_ebony"},
    "work_table": {"kind": "case", "size": (3.0, 0.9, 1.2), "doors": 5, "drawers": 1, "material": "wood", "both": True},
    "feast_table": {"kind": "feast", "size": (7.0, 0.8, 1.2)},
    "settee": {"kind": "settee", "size": (3.0, 0.95, 0.9)},
    "bath": {"kind": "bath", "size": (1.8, 0.7, 0.9)},
    "hearth": {"kind": "hearth", "size": (2.6, 1.6, 0.9), "height": 3.7},
    "fireplace": {"kind": "fireplace", "size": (2.6, 1.8, 0.6), "height": 3.7},
    "chamber_fireplace": {"kind": "fireplace", "size": (2.0, 1.35, 0.5), "height": 4.0, "breast": "wallpaper_green", "embers": True},
    "chandelier": {"kind": "chandelier", "radius": 0.55, "candles": 8, "chain": 0.75},
    "coat_stand": {"kind": "coat_stand", "height": 1.85},
}


def case(prop, size, doors, drawers, material, both=False):
    """A cased piece: a plinth, a carcass, framed doors under a row of drawers, a moulded top."""
    w, h, d = size
    top, foot = 0.045, 0.08
    body = h - top - foot
    prop.box((0, foot / 2, 0.01), (w - 0.06, foot, d - 0.08), material, grain="x", lods=(0, 1), name="plinth")
    prop.box((0, foot + body / 2, 0), (w - 0.04, body, d - 0.05), material, grain="x", lods=(0, 1), name="carcass")
    prop.box((0, h - top / 2, 0), (w, top, d), material, grain="x", lods=(0, 1), name="top")
    prop.box((0, h - top - 0.012, 0), (w - 0.02, 0.024, d - 0.025), material, grain="x", lods=(0,), name="moulding")
    prop.box((0, h / 2, 0), (w, h, d), material, grain="x", lods=(2,), name="mass")
    for side in ((-1, 1) if both else (-1,)):
        face = side * (d - 0.05) / 2
        row = min(0.17, body * 0.25) if drawers else 0.0
        width = (w - 0.08) / doors
        for n in range(doors):
            x = -w / 2 + 0.04 + width * (n + 0.5)
            low, high = foot + 0.03, h - top - 0.05 - row
            lods = (0, 1)
            # A door: a frame of rails and stiles round a sunk panel, a raised field in it.
            stile = min(0.07, width * 0.18)
            for sx in (-1, 1):
                prop.box((x + sx * (width / 2 - stile / 2 - 0.006), (low + high) / 2, face + side * 0.011), (stile, high - low, 0.022), material,
                         grain="y", lods=lods, name="stile")
            for y in (low + stile / 2, high - stile / 2):
                prop.box((x, y, face + side * 0.011), (width - 2 * stile - 0.012, stile, 0.022), material, grain="x", lods=(0,), name="rail")
            prop.box((x, (low + high) / 2, face + side * 0.006), (width - 2 * stile - 0.09, high - low - 2 * stile - 0.08, 0.012), material,
                     grain="y", lods=(0,), name="field")
            knob = x + (1 if n % 2 == 0 else -1) * (width / 2 - stile / 2 - 0.006)
            prop.box((knob, (low + high) / 2 + 0.05, face + side * 0.03), (0.022, 0.05, 0.016), "brass", lods=(0,), name="handle")
            if drawers:
                y = high + 0.02 + row / 2
                prop.box((x, y, face + side * 0.01), (width - 0.02, row - 0.02, 0.02), material, grain="x", lods=lods, name="drawer")
                prop.box((x, y, face + side * 0.028), (0.09, 0.018, 0.016), "brass", lods=(0,), name="handle")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


FALL = 0.34  # how far the feast's cloth hangs over the table's edge


def cloth_side(prop, a, b, top, foot, out, material, lods, count, wave):
    """A cloth hanging from a table's edge between two corners (x, z), in soft folds."""
    part = shape.part(prop, material, lods, "cloth")
    length = math.dist(a, b)
    along = ((b[0] - a[0]) / length, (b[1] - a[1]) / length)

    def at(s, low):
        t = s / length
        fade = min(1.0, min(t, 1 - t) * length / 0.15)
        bulge = (0.5 + 0.5 * math.sin(s * 17.0) * math.cos(s * 5.3 + 1.0)) * wave * fade
        push = (bulge + 0.012) if low else 0.004
        return (a[0] + along[0] * s + out[0] * push, foot + (0.012 * math.sin(s * 9.0) if low else 0.0) if low else top,
                a[1] + along[1] * s + out[1] * push)

    points = [(at(length * k / count, False), at(length * k / count, True)) for k in range(count + 1)]

    def normal(k):
        p, q = points[max(0, k - 1)][1], points[min(count, k + 1)][1]
        tangent = (q[0] - p[0], q[2] - p[2])
        n = (tangent[1], -tangent[0])
        if n[0] * out[0] + n[1] * out[1] < 0:
            n = (-n[0], -n[1])
        size = math.hypot(*n) or 1.0
        return (n[0] / size, 0.0, n[1] / size)

    for k in range(count):
        n0, n1 = normal(k), normal(k + 1)
        u0, u1 = length * k / count, length * (k + 1) / count
        # Two triangles: a hanging fold is not flat.
        four = [points[k][0], points[k + 1][0], points[k + 1][1], points[k][1]]
        uvs, normals = [(u0, 0), (u1, 0), (u1, top - foot), (u0, top - foot)], [n0, n1, n1, n0]
        for tri in ((0, 1, 2), (0, 2, 3)):
            shape.face(part, [four[i] for i in tri], (out[0], 0, out[1]), [uvs[i] for i in tri], [normals[i] for i in tri])


def feast(prop, size):
    """A long table under a linen cloth whose folds fall a hand and a half over its edge; under it the table's own body,
    oak boxed in between posts almost to the floor: nobody sees or shoots through it."""
    w, h, d = size
    hx, hz = w / 2 - 0.03, d / 2 - 0.03
    for lod, (along, across) in enumerate(((112, 20), (36, 8), (1, 1))):
        lods = (lod,)
        prop.box((0, h - 0.006, 0), (2 * hx + 0.008, 0.012, 2 * hz + 0.008), "linen_old", lods=lods, name="cloth top")
        for a, b, out, count in (((-hx, -hz), (hx, -hz), (0, -1), along), ((-hx, hz), (hx, hz), (0, 1), along),
                                 ((-hx, -hz), (-hx, hz), (-1, 0), across), ((hx, -hz), (hx, hz), (1, 0), across)):
            cloth_side(prop, a, b, h - 0.006, h - FALL, out, "linen_old", lods, count, 0.05 if lod < 2 else 0.0)
    prop.box((0, h + 0.0015, 0), (w - 0.5, 0.003, 0.36), "carpet_red", grain="x", lods=(0, 1), name="runner")
    # The body: boards behind a frame of posts and rails, on a plinth.
    bx, bz = hx - 0.06, hz - 0.06
    prop.box((0, 0.42, 0), (2 * bx - 0.05, 0.68, 2 * bz - 0.05), "panel_field", grain="x", name="body")
    prop.box((0, 0.05, 0), (2 * bx + 0.02, 0.1, 2 * bz + 0.02), "wood_ebony", grain="x", name="plinth")
    bays = 7
    for side in (-1, 1):
        prop.box((0, 0.135, side * (bz - 0.012)), (2 * bx, 0.07, 0.03), "wood_ebony", grain="x", lods=(0, 1), name="rail")
        prop.box((side * (bx - 0.012), 0.135, 0), (0.03, 0.07, 2 * bz), "wood_ebony", grain="z", lods=(0, 1), name="rail")
        for k in range(bays + 1):
            x = -bx + 0.04 + (2 * bx - 0.08) * k / bays
            prop.box((x, 0.43, side * (bz - 0.005)), (0.09, 0.66, 0.04), "wood_ebony", grain="y", lods=(0, 1), name="post")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def settee(prop, size):
    w, h, d = size
    frame, stuff = "wood_ebony", "carpet_red"
    for x in (-w / 2 + 0.08, 0, w / 2 - 0.08):
        for z in (-d / 2 + 0.08, d / 2 - 0.08):
            prop.box((x, 0.07, z), (0.07, 0.14, 0.07), frame, grain="y", lods=(0,), name="foot")
    prop.box((0, 0.2, 0), (w - 0.04, 0.12, d - 0.06), frame, grain="x", lods=(0, 1), name="rail")
    for n in range(3):  # the seat's cushions, a hair apart, and the back's
        x = (n - 1) * (w - 0.36) / 3
        prop.box((x, 0.35, -0.08), ((w - 0.36) / 3 - 0.012, 0.18, d - 0.3), stuff, lods=(0, 1), name="cushion")
        prop.box((x, 0.355, -0.08), ((w - 0.36) / 3 - 0.05, 0.2, d - 0.34), stuff, lods=(0,), name="cushion")
        prop.box((x, 0.67, d / 2 - 0.2), ((w - 0.36) / 3 - 0.012, 0.46, 0.14), stuff, rotate=(9, 0, 0), lods=(0, 1), name="back")
    for side in (-1, 1):
        prop.box((side * (w / 2 - 0.1), 0.42, 0), (0.17, 0.34, d - 0.06), stuff, grain="z", lods=(0, 1), name="arm")
        prop.box((side * (w / 2 - 0.1), 0.61, -0.01), (0.2, 0.04, d - 0.04), frame, grain="z", lods=(0, 1), name="arm rest")
    prop.box((0, 0.56, d / 2 - 0.07), (w - 0.1, 0.74, 0.05), frame, grain="x", lods=(0, 1), name="back board")
    prop.box((0, h - 0.025, d / 2 - 0.08), (w - 0.06, 0.05, 0.09), frame, grain="x", lods=(0, 1), name="crest")
    prop.box((0, 0.22, 0), (w, 0.44, d), stuff, lods=(2,), name="mass")
    prop.box((0, h / 2, d / 2 - 0.1), (w, h, 0.2), stuff, lods=(2,), name="mass")
    prop.collide((0, 0.4, 0), (w / 2, 0.4, d / 2))


def ring(prop, material, lods, profile, sides, stretch, name):
    """An oval vessel: a lathe drawn out along X by `stretch` metres; `profile` goes up outside, over the rim and down
    inside, closed by its last ring."""
    part = shape.part(prop, material, lods, name)

    def at(r, y, k):
        a = 2 * math.pi * (k % sides) / sides
        x = r * math.cos(a)
        return (x + (stretch / 2 if x > 1e-9 else -stretch / 2 if x < -1e-9 else 0.0), y, r * math.sin(a))

    for (r0, y0), (r1, y1) in zip(profile, profile[1:]):
        for k in range(sides):
            four = [at(r0, y0, k), at(r0, y0, k + 1), at(r1, y1, k + 1), at(r1, y1, k)]
            a = 2 * math.pi * (k + 0.5) / sides
            n = ((y1 - y0) * math.cos(a), -(r1 - r0), (y1 - y0) * math.sin(a))
            for tri in ((0, 1, 2), (0, 2, 3)):
                shape.face(part, [four[i] for i in tri], n, [(p[0] + p[2], p[1]) for p in (four[i] for i in tri)])
    r, y = profile[-1]
    shape.face(part, [at(r, y, k) for k in range(sides)], (0, 1, 0), [(p[0], p[2]) for p in (at(r, y, k) for k in range(sides))])


def bath(prop, size):
    w, h, d = size
    r = d / 2
    outer = [(r * 0.72, 0.09), (r * 0.9, 0.3), (r * 0.94, h - 0.05), (r, h - 0.03), (r, h), (r * 0.88, h), (r * 0.8, 0.32), (r * 0.6, 0.16)]
    ring(prop, "copper", (0,), outer, 24, w - d, "tub")
    ring(prop, "copper", (1,), [outer[i] for i in (0, 1, 4, 5, 7)], 14, w - d, "tub")
    prop.box((0, h / 2, 0), (w, h, d), "copper", lods=(2,), name="tub")
    for x in (-w / 2 + 0.42, w / 2 - 0.42):
        for z in (-0.2, 0.2):
            prop.box((x, 0.06, z), (0.06, 0.12, 0.06), "iron", lods=(0, 1), name="foot")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def hearth(prop, size, height):
    """The kitchen's great hearth: jambs and a hood of rubble over an open firebox, a crane with a cauldron, irons."""
    w, h, d = size
    jamb, beam = 0.42, 0.24
    front, back = -d / 2, d / 2
    lods = (0, 1)
    for side in (-1, 1):
        prop.box((side * (w / 2 - jamb / 2), (h - beam) / 2, 0), (jamb, h - beam, d), "rubble", grain="y", aligned=True, lods=lods, name="jamb")
        prop.box((side * (w / 2 - jamb - 0.004), (h - beam) / 2, 0.04), (0.012, h - beam, d - 0.08), "soot_stone", grain="y", aligned=True, lods=lods, name="soot")
    prop.box((0, (h - beam) / 2, back - 0.05), (w - 2 * jamb, h - beam, 0.1), "soot_stone", grain="y", aligned=True, lods=lods, name="fireback")
    prop.box((0, 0.05, 0), (w - 2 * jamb, 0.1, d), "soot_stone", lods=lods, name="hearthstone")
    prop.box((0, h - beam / 2, -0.02), (w + 0.1, beam, d + 0.0), "wood_dark", grain="x", lods=lods, name="beam")
    # The hood draws in from the beam to the chimney at the ceiling.
    part = shape.part(prop, "rubble", (0, 1, 2), "hood")
    x0, x1, z0, z1 = -w / 2, w / 2, front, back
    t0, t1, tz = -0.55, 0.55, back - 0.45
    for points, n in (([(x0, h, z0), (x1, h, z0), (t1, height, tz), (t0, height, tz)], (0, 0.3, -1)),
                      ([(x0, h, z0), (x0, h, z1), (t0, height, z1), (t0, height, tz)], (-1, 0.3, 0)),
                      ([(x1, h, z0), (x1, h, z1), (t1, height, z1), (t1, height, tz)], (1, 0.3, 0))):
        if n[0]:
            for tri in ((0, 1, 2), (0, 2, 3)):
                shape.face(part, [points[i] for i in tri], n, [(points[i][2], -points[i][1]) for i in tri])
        else:
            shape.face(part, points, n, [(p[0], -p[1]) for p in points])
    prop.box((0, h / 2, 0), (w, h, d), "rubble", grain="y", aligned=True, lods=(2,), name="mass")
    # Logs on two irons, the crane and its pot.
    for x, y, yaw in ((-0.15, 0.2, 86), (0.2, 0.2, 95), (0.02, 0.32, 78)):
        prop.lathe([(0.06, -0.38), (0.065, 0.0), (0.055, 0.38)], 7, "pitch", centre=(x, y, 0.1), rotate=(0, yaw - 90, 90), lods=(0,), name="log", caps=(True, True))
    for x in (-0.45, 0.45):
        prop.box((x, 0.2, -0.05), (0.03, 0.22, 0.03), "iron", lods=(0,), name="firedog")
        prop.box((x, 0.13, 0.1), (0.03, 0.03, 0.4), "iron", lods=(0,), name="firedog")
    prop.box((0, 1.2, 0.05), (w - 2 * jamb, 0.035, 0.035), "iron", grain="x", lods=(0,), name="crane")
    prop.box((0.28, 1.05, 0.05), (0.012, 0.3, 0.012), "iron", lods=(0,), name="hook")
    pot = [(0.08, 0.56), (0.17, 0.6), (0.2, 0.72), (0.17, 0.84), (0.19, 0.87), (0.165, 0.87), (0.14, 0.8)]
    prop.lathe(pot, 14, "cast_iron", centre=(0.28, 0, 0.05), lods=(0,), name="pot", smooth=True, caps=(True, True))
    prop.box((0.28, 0.9, 0.05), (0.3, 0.012, 0.012), "iron", lods=(0,), name="pot's bail")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))
    prop.collide((0, (h + height) / 2, 0.2), (0.75, (height - h) / 2, d / 2 - 0.2))


def fireplace(prop, size, height, breast="wallpaper", embers=False):
    """A dressed stone chimneypiece: pilasters, a frieze, a deep mantel, and the papered breast over it. `embers`: the fire has
    burnt down to them."""
    w, h, d = size
    front, back = -d / 2, d / 2
    jamb, frieze, shelf = 0.4, 0.34, 0.09
    lods = (0, 1)
    opening = h - shelf - frieze
    for side in (-1, 1):
        x = side * (w / 2 - 0.1 - jamb / 2)
        prop.box((x, opening / 2, 0.03), (jamb, opening, d - 0.06), "ashlar", grain="y", aligned=True, lods=lods, name="jamb")
        prop.box((x, opening / 2 + 0.05, front + 0.05), (jamb * 0.5, opening - 0.3, 0.05), "ashlar", grain="y", lods=(0,), name="pilaster")
        prop.box((x, 0.07, front + 0.045), (jamb + 0.04, 0.14, 0.09), "ashlar", lods=(0,), name="base")
        prop.box((x, opening - 0.05, front + 0.045), (jamb + 0.04, 0.1, 0.09), "ashlar", lods=(0,), name="capital")
        prop.box((x - side * (jamb / 2 + 0.004), opening / 2, 0.06), (0.012, opening, d - 0.12), "soot_stone", grain="y", aligned=True, lods=lods, name="soot")
    inner = w - 0.2 - 2 * jamb
    prop.box((0, opening / 2, back - 0.05), (inner, opening, 0.1), "soot_stone", grain="y", aligned=True, lods=lods, name="fireback")
    prop.box((0, 0.03, 0), (inner, 0.06, d), "soot_stone", lods=lods, name="hearthstone")
    prop.box((0, opening + frieze / 2, 0.02), (w - 0.2, frieze, d - 0.04), "ashlar", grain="x", aligned=True, lods=lods, name="frieze")
    prop.box((0, opening + frieze / 2, front + 0.03), (0.5, frieze * 0.62, 0.05), "ashlar", lods=(0,), name="tablet")
    prop.box((0, h - shelf / 2, 0), (w, shelf, d), "ashlar", grain="x", lods=lods, name="mantel")
    prop.box((0, h - shelf - 0.025, 0.02), (w - 0.1, 0.05, d - 0.04), "ashlar", grain="x", lods=(0,), name="mantel")
    prop.box((0, (h + height) / 2, back - 0.1), (w - 0.4, height - h, 0.2), breast, grain="y", aligned=True, lods=(0, 1, 2), name="breast")
    prop.box((0, h / 2, 0), (w, h, d), "ashlar", lods=(2,), name="mass")
    for x, y, yaw in ((-0.15, 0.13, 86), (0.18, 0.13, 95), (0.0, 0.24, 80)):
        prop.lathe([(0.05, -0.3), (0.055, 0.0), (0.045, 0.3)], 7, "pitch", centre=(x, y, 0.02), rotate=(0, yaw - 90, 90), lods=(0,), name="log", caps=(True, True))
    if embers:
        for n in range(16):
            r = prop.random
            at = (r.uniform(-0.26, 0.26), 0.075 + r.uniform(0.0, 0.03), r.uniform(-0.1, 0.12))
            prop.box(at, (r.uniform(0.04, 0.08), r.uniform(0.03, 0.05), r.uniform(0.04, 0.07)), "ember" if n % 3 else "pitch",
                     rotate=(r.uniform(-25, 25), r.uniform(0, 90), 0), lods=(0, 1) if n % 2 else (0,), name="embers")
        prop.box((0, 0.064, 0.01), (0.62, 0.012, 0.3), "pitch", lods=lods, name="ash")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def chandelier(prop, radius, candles, chain):
    """An iron ring of candles on three chains; the pivot is the ring's lowest point, the ceiling `chain` and the ring's
    height over it."""
    sides = 24
    prop.lathe([(radius - 0.012, 0.02), (radius + 0.012, 0.02), (radius + 0.012, 0.07), (radius - 0.012, 0.07), (radius - 0.012, 0.02)],
               sides, "iron", lods=(0, 1), name="ring")
    prop.lathe([(0.02, 0.0), (0.05, 0.03), (0.05, 0.08), (0.02, 0.12)], 8, "iron", lods=(0,), name="boss", caps=(True, True))
    for n in range(4):
        prop.box((0, 0.045, 0), (2 * radius, 0.02, 0.02), "iron", rotate=(0, 45 * n, 0), grain="x", lods=(0, 1) if n % 2 == 0 else (0,), name="spoke")
    for n in range(candles):
        a = 2 * math.pi * (n + 0.5) / candles
        x, z = radius * math.cos(a), radius * math.sin(a)
        prop.lathe([(0.012, 0.07), (0.04, 0.085), (0.04, 0.095)], 8, "iron", centre=(x, 0, z), lods=(0,), name="pan", caps=(False, True))
        prop.lathe([(0.014, 0.09), (0.013, 0.19)], 7, "wax", centre=(x, 0, z), lods=(0, 1), name="candle", caps=(False, True))
    top = chain
    for n in range(3):
        a = 2 * math.pi * n / 3
        x, z = radius * math.cos(a), radius * math.sin(a)
        run = math.hypot(radius, top - 0.07)
        prop.box((x / 2, (0.07 + top) / 2, z / 2), (0.012, run, 0.012), "iron", grain="y", lods=(0, 1), name="chain",
                 rotate=(0, -math.degrees(a), math.degrees(math.atan2(radius, top - 0.07))))
    prop.lathe([(0.07, top), (0.03, top + 0.05), (0.012, top + 0.06)], 8, "iron", lods=(0, 1), name="rose", caps=(True, True))
    prop.box((0, top + 0.05, 0), (0.016, 0.1, 0.016), "iron", lods=(0, 1), name="chain")
    prop.box((0, 0.05, 0), (2 * radius, 0.08, 2 * radius), "iron", lods=(2,), name="mass")
    prop.collide((0, 0.05, 0), (radius, 0.05, radius))


def coat_stand(prop, height):
    prop.lathe([(0.03, 0.03), (0.03, 0.5), (0.022, 0.6), (0.03, 0.7), (0.022, height - 0.1), (0.035, height - 0.04), (0.02, height)], 10,
               "wood_ebony", lods=(0,), name="pole", smooth=True, caps=(True, True))
    prop.box((0, height / 2, 0), (0.05, height, 0.05), "wood_ebony", lods=(1,), name="pole")
    prop.box((0, height / 2, 0), (0.08, height, 0.08), "wood_ebony", lods=(2,), name="pole")
    for n in range(4):
        a = 90 * n + 45
        c, s = math.cos(math.radians(a)), -math.sin(math.radians(a))
        prop.box((c * 0.15, 0.03, s * 0.15), (0.34, 0.06, 0.05), "wood_ebony", rotate=(0, a, 0), grain="x", lods=(0, 1), name="foot")
        prop.box((c * 0.09, height - 0.16, s * 0.09), (0.18, 0.022, 0.022), "wood_ebony", rotate=(0, a, 35), grain="x", lods=(0,), name="peg")
    # What hangs there: a cloak and a coat, gathered at the shoulder.
    for a, material, long in ((45, "wool_red", 1.15), (225, "leather", 0.95)):
        c, s = math.cos(math.radians(a)), -math.sin(math.radians(a))
        top = height - 0.12
        prop.lathe([(0.17, top - long), (0.15, top - long * 0.6), (0.12, top - 0.18), (0.05, top)], 9, material,
                   centre=(c * 0.15, 0, s * 0.15), lods=(0, 1), name="cloak", caps=(True, True), smooth=True)
    prop.collide((0, height / 2, 0), (0.2, height / 2, 0.2))


KINDS = {"case": case, "feast": feast, "settee": settee, "bath": bath, "hearth": hearth, "fireplace": fireplace, "chandelier": chandelier,
         "coat_stand": coat_stand}


def build(prop, kind, **parameters):
    KINDS[kind](prop, **parameters)
