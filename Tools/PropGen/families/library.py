"""The mayor's library: cases of books up to a cornice (three, so that no two beside each other hold the same), a ladder
leaning on them, a wing chair, a globe in its stand, a reading desk with an open book, a desk lamp under a brass shade, a
draught screen of three leaves. The front of a piece faces -Z, its back stands at +Z against the wall; the ladder leans
towards +Z."""

import math

from propgen import shape

FAMILY = "library"
BUDGET = "big"
KIT = ("shape.py",)
VARIANTS = {
    "case_a": {"kind": "case", "size": (2.0, 2.6, 0.42), "shelves": 5},
    "case_b": {"kind": "case", "size": (2.0, 2.6, 0.42), "shelves": 5},
    "case_c": {"kind": "case", "size": (2.0, 2.6, 0.42), "shelves": 5},
    "ladder": {"kind": "ladder", "height": 2.55, "width": 0.46, "lean": 0.62},
    "wing_chair": {"kind": "wing_chair", "size": (0.78, 1.18, 0.8)},
    "globe": {"kind": "globe", "radius": 0.27, "height": 1.12},
    "reading_desk": {"kind": "reading_desk", "size": (0.62, 1.12, 0.5)},
    "desk_lamp": {"kind": "desk_lamp", "height": 0.46},
    "screen": {"kind": "screen", "leaf": 0.66, "height": 1.36, "fold": 16.0},
}

WOOD = "wood_ebony"
COVERS = ("leather_tan", "leather_red", "leather_green", "leather_tan", "leather", "leather_red")


def case(prop, size, shelves):
    """A cupboard below, shelves of books above, a cornice. Two bays with an upright between them."""
    w, h, d = size
    front, back = -d / 2, d / 2
    base, cornice, side = 0.62, 0.14, 0.05
    near = (0, 1)
    prop.box((0, 0.05, 0.015), (w - 0.02, 0.1, d - 0.03), WOOD, grain="x", lods=near, name="plinth")
    prop.box((0, 0.1 + (base - 0.13) / 2, 0.015), (w - 0.01, base - 0.13, d - 0.03), WOOD, grain="x", lods=near, name="cupboard")
    prop.box((0, base - 0.015, 0), (w, 0.03, d), WOOD, grain="x", lods=near, name="ledge")
    for n in range(4):  # the cupboard's doors, a raised field in each
        x = -w / 2 + w / 4 * (n + 0.5)
        prop.box((x, 0.345, front + 0.009), (w / 4 - 0.03, 0.42, 0.018), WOOD, grain="y", lods=near, name="door")
        prop.box((x, 0.345, front - 0.002), (w / 4 - 0.15, 0.3, 0.012), WOOD, grain="y", lods=(0,), name="field")
        prop.box((x + (0.19 if n % 2 == 0 else -0.19), 0.38, front - 0.006), (0.018, 0.045, 0.014), "brass", lods=(0,), name="handle")
    top = h - cornice
    deep = d - 0.08  # the shelves stand back from the cupboard's front
    middle = back - deep / 2
    for x in (-w / 2 + side / 2, 0, w / 2 - side / 2):
        prop.box((x, (base + top) / 2, middle), (side, top - base, deep), WOOD, grain="y", lods=near, name="upright")
    prop.box((0, (base + top) / 2, back - 0.008), (w - 0.02, top - base, 0.016), WOOD, grain="y", lods=near, name="back")
    prop.box((0, top + 0.03, middle - 0.01), (w, 0.06, deep + 0.02), WOOD, grain="x", lods=near, name="frieze")
    prop.box((0, top + 0.08, middle - 0.03), (w, 0.04, deep + 0.06), WOOD, grain="x", lods=(0,), name="cornice")
    prop.box((0, h - 0.02, 0), (w, 0.04, d), WOOD, grain="x", lods=near, name="cornice")
    step = (top - base) / shelves
    for level in range(shelves):
        floor = base + step * level
        if level:
            prop.box((0, floor - 0.0125, middle), (w - 0.02, 0.025, deep), WOOD, grain="x", lods=near, name="shelf")
        room = step - 0.045
        for bay in (-1, 1):
            low, high = sorted((bay * (side / 2 + 0.008), bay * (w / 2 - side - 0.008)))
            books(prop, low, high, floor, room, back - deep + 0.03, deep - 0.06, level)
    # Far away: the case, its books one dark block in it.
    prop.box((0, base / 2, 0), (w, base, d), WOOD, grain="x", lods=(2,), name="mass")
    prop.box((0, (base + top) / 2, middle + 0.03), (w - 0.1, top - base, deep - 0.06), "leather_red", lods=(2,), name="books")
    for x in (-w / 2 + side / 2, w / 2 - side / 2):
        prop.box((x, (base + top) / 2, middle), (side, top - base, deep), WOOD, grain="y", lods=(2,), name="upright")
    prop.box((0, h - cornice / 2, 0), (w, cornice, d), WOOD, grain="x", lods=(2,), name="cornice")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))


def books(prop, low, high, floor, room, front, deep, level):
    """A row of books in sets (a set is one height and one leather), a gap where one was taken, one leaning beside it.
    Thick folios stand on the lower shelves. Only the faces that show are made: the spine, the top and the sides."""
    r = prop.random
    x, row = low, 0.0
    while x < high - 0.03:
        if r.random() < 0.1:
            x += r.uniform(0.05, 0.14)
            continue
        thick = r.uniform(0.05, 0.075) if level < 2 else r.uniform(0.032, 0.055)
        tall = min(room, r.uniform(0.27, 0.34) if level < 2 else r.uniform(0.2, 0.29))
        depth = min(deep, tall * 0.74)
        cover, count = r.choice(COVERS), r.choice((1, 1, 2, 3, 4, 5))
        banded = r.random() < 0.3
        for _ in range(count):
            if x + thick > high:
                break
            each = tall - r.uniform(0.0, 0.006)
            volume(prop, x, floor, front + r.uniform(0.0, 0.012), thick - 0.002, each, depth, cover, banded)
            x += thick
            row = max(row, each)
        if x + 0.05 > high:
            break
    prop.box(((low + high) / 2, floor + row * 0.45, front + 0.03 + deep / 4), (high - low - 0.02, row * 0.9, deep / 2), "leather_red", lods=(1,), name="books")


def volume(prop, x, y, z, thick, tall, depth, cover, banded):
    part = shape.part(prop, cover, (0,), "book")
    a, b, c, d, e, f = x, x + thick, y, y + tall, z, z + depth
    shape.face(part, [(a, c, e), (b, c, e), (b, d, e), (a, d, e)], (0, 0, -1), [(0, 0), (1, 0), (1, 1), (0, 1)])
    shape.face(part, [(a, c, e), (a, d, e), (a, d, f), (a, c, f)], (-1, 0, 0), [(0, 0), (1, 0), (1, 1), (0, 1)])
    shape.face(part, [(b, c, e), (b, d, e), (b, d, f), (b, c, f)], (1, 0, 0), [(0, 0), (1, 0), (1, 1), (0, 1)])
    pages = shape.part(prop, "paper", (0,), "pages")
    shape.face(pages, [(a, d, e), (b, d, e), (b, d, f), (a, d, f)], (0, 1, 0), [(0, 0), (1, 0), (1, 1), (0, 1)])
    if banded:  # a title's gilt band across the spine
        band = shape.part(prop, "brass", (0,), "band")
        low, high = y + tall * 0.7, y + tall * 0.74
        shape.face(band, [(a + 0.004, low, e - 0.0008), (b - 0.004, low, e - 0.0008), (b - 0.004, high, e - 0.0008), (a + 0.004, high, e - 0.0008)], (0, 0, -1),
                   [(0, 0), (1, 0), (1, 1), (0, 1)])


def ladder(prop, height, width, lean):
    """Two rails and flat treads, leaning with its head towards +Z; its foot and its head are `lean` metres apart."""
    angle = math.degrees(math.atan2(lean, height))
    length = math.hypot(height, lean)
    for side in (-1, 1):
        prop.box((side * width / 2, height / 2 - 0.006, 0), (0.035, length - 0.03, 0.07), "wood", rotate=(angle, 0, 0), grain="y", board=True, lods=(0, 1), name="rail")
    steps = 8
    for n in range(steps):
        y = height * (n + 1) / (steps + 0.7)
        prop.box((0, y, -lean / 2 + lean * y / height), (width - 0.03, 0.025, 0.09), "wood", grain="x", board=True, lods=(0, 1), name="tread")
    prop.box((0, height / 2, 0), (width + 0.03, length - 0.03, 0.05), "wood", rotate=(angle, 0, 0), grain="y", lods=(2,), name="ladder")
    # What a body meets: the foot, and the leaning part over a man's head stays free.
    prop.collide((0, height / 4, -lean / 4), (width / 2 + 0.02, height / 4, lean / 4))


def wing_chair(prop, size):
    w, h, d = size
    stuff, near = "leather_green", (0, 1)
    for x in (-w / 2 + 0.07, w / 2 - 0.07):
        for z in (-d / 2 + 0.08, d / 2 - 0.08):
            prop.lathe([(0.018, 0.0), (0.03, 0.05), (0.022, 0.09), (0.034, 0.16)], 8, WOOD, centre=(x, 0, z), lods=(0,), name="foot", smooth=True, caps=(True, True))
    prop.box((0, 0.22, 0.0), (w - 0.06, 0.14, d - 0.08), stuff, grain="x", lods=near, name="seat rail")
    prop.box((0, 0.165, 0.0), (w - 0.04, 0.03, d - 0.06), WOOD, grain="x", lods=(0,), name="rail")
    cushion(prop, (0, 0.375, -0.07), (w - 0.24, 0.17, d - 0.24), stuff, 0.035)
    cushion(prop, (0, 0.76, d / 2 - 0.15), (w - 0.22, 0.78, 0.15), stuff, 0.045, rotate=(9, 0, 0))
    for side in (-1, 1):
        x = side * (w / 2 - 0.07)
        cushion(prop, (x, 0.42, -0.02), (0.13, 0.38, d - 0.1), stuff, 0.03)
        prop.lathe([(0.062, -(d - 0.12) / 2), (0.068, 0.0), (0.062, (d - 0.12) / 2)], 10, stuff, centre=(x, 0.62, -0.02), rotate=(90, 0, 0), lods=(0,), name="arm roll", smooth=True, caps=(True, True))
        cushion(prop, (x, 0.86, d / 2 - 0.2), (0.085, 0.52, 0.27), stuff, 0.03)  # the wings
        for n in range(5):  # brass nails along the arm's front
            prop.box((x, 0.3 + 0.06 * n, -d / 2 + 0.026), (0.012, 0.012, 0.008), "brass", lods=(0,), name="nail")
    prop.box((0, 0.27, 0), (w, 0.54, d), stuff, lods=(2,), name="mass")
    prop.box((0, h / 2 + 0.05, d / 2 - 0.12), (w - 0.06, h - 0.1, 0.22), stuff, lods=(2,), name="mass")
    prop.collide((0, 0.32, 0), (w / 2, 0.32, d / 2))
    prop.collide((0, 0.86, d / 2 - 0.14), (w / 2, 0.3, 0.14))


def cushion(prop, centre, size, material, soft, rotate=(0, 0, 0)):
    """A stuffed block: two boxes, the outer thinner by `soft` on each side, so its edges are broken."""
    x, y, z = size
    thin = min(range(3), key=lambda i: size[i])
    inner = [s - 2 * soft for s in size]
    inner[thin] = size[thin]
    outer = list(size)
    outer[thin] = size[thin] - 2 * soft * 0.6
    prop.box(centre, tuple(outer), material, rotate=rotate, lods=(0, 1), name="cushion")
    prop.box(centre, tuple(inner), material, rotate=rotate, lods=(0,), name="cushion")


def globe(prop, radius, height):
    """A globe on a turned stand of three legs, a wooden horizon ring round it and a brass meridian."""
    y = height - radius - 0.03
    for lod, (rings, sides) in enumerate(((10, 20), (6, 10), (3, 6))):
        # Seas the colour of old varnish, three bands of land in darker leather round them.
        profile = [(radius * math.sin(math.pi * k / rings) + 1e-4, y - radius * math.cos(math.pi * k / rings)) for k in range(rings + 1)]
        prop.lathe(profile, sides, "globe", lods=(lod,), name="globe", smooth=True)
    for lod, sides in ((0, 24), (1, 12)):
        prop.lathe([(radius + 0.012, y - 0.014), (radius + 0.075, y - 0.014), (radius + 0.075, y + 0.014), (radius + 0.012, y + 0.014), (radius + 0.012, y - 0.014)], sides, WOOD, lods=(lod,), name="horizon")
    steps = 20
    path = [((radius + 0.012) * math.sin(2 * math.pi * k / steps), y + (radius + 0.012) * math.cos(2 * math.pi * k / steps), 0.0) for k in range(steps + 1)]
    shape.rod(prop, path, [0.007] * len(path), 4, "brass", (0,), "meridian")
    prop.lathe([(0.035, 0.24), (0.05, 0.3), (0.028, 0.36), (0.04, 0.46), (0.022, y - radius - 0.03), (0.045, y - radius - 0.012)], 10, WOOD, lods=(0, 1), name="stem", smooth=True, caps=(True, True))
    for n in range(3):
        a = math.radians(120 * n + 30)
        c, s = math.cos(a), math.sin(a)
        shape.rod(prop, [(0.02 * c, 0.3, 0.02 * s), (0.16 * c, 0.22, 0.16 * s), (0.25 * c, 0.028, 0.25 * s), (0.3 * c, 0.0156, 0.3 * s)], [0.024, 0.022, 0.018, 0.018], 6, WOOD, (0, 1), "leg")
        shape.rod(prop, [(0.24 * c, 0.05, 0.24 * s), (0.3 * c, 0.3, 0.3 * s), ((radius + 0.045) * c, y - 0.014, (radius + 0.045) * s)], [0.012, 0.014, 0.012], 5, WOOD, (0,), "strut")
    prop.box((0, 0.15, 0), (0.3, 0.3, 0.3), WOOD, lods=(2,), name="stand")
    prop.box((0, 0.45, 0), (0.07, 0.4, 0.07), WOOD, lods=(2,), name="stand")
    prop.collide((0, height / 2, 0), (radius + 0.05, height / 2, radius + 0.05))


def reading_desk(prop, size):
    """A lectern on a turned post, its slope towards -Z, a folio open on it."""
    w, h, d = size
    tilt = -24.0
    for a in (0, 90):
        prop.box((0, 0.035, 0), (0.46, 0.07, 0.07), WOOD, rotate=(0, a + 45, 0), grain="x", lods=(0, 1), name="foot")
    prop.lathe([(0.05, 0.05), (0.06, 0.12), (0.032, 0.18), (0.045, 0.4), (0.03, 0.62), (0.05, 0.8), (0.04, h - 0.2)], 12, WOOD, lods=(0,), name="post", smooth=True, caps=(True, True))
    prop.box((0, h / 2 - 0.05, 0), (0.07, h - 0.1, 0.07), WOOD, grain="y", lods=(1, 2), name="post")
    y = h - 0.14
    prop.box((0, y, 0), (w, 0.03, d - 0.08), WOOD, rotate=(tilt, 0, 0), grain="x", lods=(0, 1, 2), name="slope")
    rad = math.radians(tilt)

    def on(z, up):  # a point on the slope
        return (0.0, y + up * math.cos(rad) - z * math.sin(rad), z * math.cos(rad) + up * math.sin(rad))

    lip = on(-(d - 0.08) / 2 + 0.012, 0.03)
    prop.box(lip, (w, 0.05, 0.022), WOOD, rotate=(tilt, 0, 0), grain="x", lods=(0, 1), name="lip")
    for side in (-1, 1):
        cx, cy, cz = on(0.0, 0.022)
        prop.box((side * 0.125, cy, cz), (0.25, 0.008, 0.33), "leather", rotate=(tilt, 0, 0), lods=(0, 1), name="cover")
        cx, cy, cz = on(0.0, 0.036)
        prop.box((side * 0.118, cy, cz), (0.232, 0.022, 0.31), "paper", rotate=(tilt, 0, 0), lods=(0, 1), name="pages")
        for n in range(9):
            cx, cy, cz = on(0.11 - 0.026 * n, 0.0475)
            prop.box((side * 0.118, cy, cz), (0.18 if n % 4 != 3 else 0.12, 0.001, 0.005), "ink", rotate=(tilt, 0, 0), lods=(0,), name="line")
    prop.collide((0, h / 2, 0), (0.2, h / 2, 0.2))


def desk_lamp(prop, height):
    """A candle under a brass shade on a rod: it lights the desk and keeps the reader's eyes, and the room, in the dark."""
    prop.lathe([(0.085, 0.0), (0.085, 0.012), (0.03, 0.024)], 14, "brass", lods=(0, 1), name="foot", caps=(True, True))
    shape.rod(prop, [(0.055, 0.01, 0), (0.055, height, 0)], [0.006, 0.005], 6, "brass", (0, 1), "rod")
    prop.lathe([(0.034, 0.05), (0.04, 0.058)], 12, "brass", lods=(0, 1), name="pan", caps=(True, True))
    prop.lathe([(0.012, 0.022), (0.012, 0.05)], 8, "brass", lods=(0,), name="stem")
    prop.lathe([(0.014, 0.058), (0.013, 0.2)], 8, "wax", lods=(0, 1), name="candle", caps=(False, True))
    shade = [(0.13, height - 0.13), (0.07, height - 0.035), (0.03, height - 0.02)]
    for lod, sides in ((0, 18), (1, 10)):
        prop.lathe(shade, sides, "brass", lods=(lod,), name="shade", smooth=True, caps=(False, True))
        prop.lathe([(r - 0.002, y - 0.001) for r, y in shade], sides, "brass", lods=(lod,), name="shade inside", smooth=True, inside=True)
    prop.lathe([(0.008, height - 0.02), (0.014, height - 0.01), (0.004, height)], 8, "brass", lods=(0,), name="finial", caps=(True, True))
    prop.lathe([(0.085, 0.0), (0.02, 0.05), (0.02, height - 0.14)], 6, "brass", lods=(2,), name="lamp", caps=(True, True))
    prop.lathe([(0.13, height - 0.13), (0.03, height)], 6, "brass", lods=(2,), name="lamp", caps=(True, True))
    prop.collide((0, height / 2, 0), (0.09, height / 2, 0.09))


def screen(prop, leaf, height, fold):
    """Three leaves of printed cloth, studded round, in dark frames, standing in a shallow zigzag along X: chest high, it hides a
    crouching thief and leaves the room in view."""
    run = leaf * math.cos(math.radians(fold))
    for n in (-1, 0, 1):
        turn = fold if n % 2 else -fold
        a = math.radians(turn)
        c, s = math.cos(a), math.sin(a)

        def at(along, y, out=0.0):
            return (n * run + along * c + out * s, y, -along * s + out * c)

        for side in (-1, 1):
            prop.box(at(side * (leaf / 2 - 0.022), height / 2), (0.044, height, 0.032), WOOD, rotate=(0, turn, 0), grain="y", lods=(0, 1), name="stile")
        for y in (0.1, height * 0.5, height - 0.03):
            prop.box(at(0, y), (leaf - 0.088, 0.06, 0.028), WOOD, rotate=(0, turn, 0), grain="x", lods=(0,), name="rail")
        prop.box(at(0, height / 2 + 0.035), (leaf - 0.08, height - 0.13, 0.012), "wallpaper", rotate=(0, turn, 0), grain="y", lods=(0, 1), name="cloth")
        for y in (0.15, height * 0.5 - 0.05, height * 0.5 + 0.05, height - 0.08):
            for k in range(5):
                along = (k - 2) * (leaf - 0.16) / 4
                prop.box(at(along, y), (0.012, 0.012, 0.018), "brass", rotate=(0, turn, 0), lods=(0,), name="stud")
        prop.box(at(0, height / 2), (leaf, height, 0.03), "wallpaper", rotate=(0, turn, 0), lods=(2,), name="leaf")
    prop.collide((0, height / 2, 0), (1.5 * run, height / 2, 0.06))


KINDS = {"case": case, "ladder": ladder, "wing_chair": wing_chair, "globe": globe, "reading_desk": reading_desk, "desk_lamp": desk_lamp, "screen": screen}


def build(prop, kind, **parameters):
    KINDS[kind](prop, **parameters)
