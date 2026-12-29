"""The lane's stonework (Tools/BuildDemoProject.py, `build_street`): its houses' ground floors with real relief
(propgen/relief.py), their windows and doorways let into the wall, dressed quoins where one house meets the next; the
front, the churchyard's wall and the gate at the lane's ends; the kerb; the church's tower in the fog. A front runs along
X like the kit's walls, its face at z = 0 towards the street (-Z), the pivot in the middle of its foot. The relief only goes
into the wall: the kit's plain walls, which the scene keeps for bodies and eyes, have their faces on the stones' faces."""

import math

from families import wall as kit_wall

FAMILY = "street_stone"
BUDGET = "masonry"
SHARED = True
ENGINE = "blender"
KIT = ("relief.py", "stonework.py", "../families/wall.py", "../families/arch.py")
PIVOT = "face"

BAY = 4.0
HEIGHT = 4.0
STEP, DEPTH = 0.03, 0.05
JETTY = 0.4            # how far the upper storeys reach out over the wall (timber.py)
REVEAL = 0.1           # the panes' and the doors' depth in the wall
WARM, DARK, MOSSY = "street_rubble", "street_rubble_dark", "street_rubble_mossy"
# A house: its two bays' ground floors along X (the west row's from north to south, the east row's from south to north) and
# its stone. The scene checks them against its plan (STREET_PLAN).
VARIANTS = {
    "west_0": {"kind": "house", "bays": ("window", "door"), "stone": DARK},
    "west_1": {"kind": "house", "bays": ("plain", "window"), "stone": MOSSY},
    "tavern": {"kind": "house", "bays": ("door", "window"), "stone": WARM, "pane": "tavern_pane"},
    "west_3": {"kind": "house", "bays": ("plain", "door"), "stone": DARK},
    "east_0": {"kind": "house", "bays": ("window", "door"), "stone": MOSSY},
    "east_1": {"kind": "house", "bays": ("door", "plain"), "stone": DARK},
    "east_2": {"kind": "house", "bays": ("plain", "window"), "stone": WARM},
    "east_3": {"kind": "house", "bays": ("window", "door"), "stone": DARK},
    "north_house": {"kind": "front", "length": 6.0, "height": HEIGHT, "window": 1.0, "stone": DARK},
    "churchyard": {"kind": "yard", "length": 2.8, "height": 3.2, "stone": MOSSY},
    "gate": {"kind": "gate", "length": 6.8, "height": 7.2, "stone": DARK},
    "kerb": {"kind": "kerb", "length": 34.0},
    "chimney": {"kind": "chimney"},
    "tower": {"kind": "tower", "side": 7.0, "height": 28.0},
}


def build(kit, kind, **parameters):
    {"house": house, "front": front, "yard": yard, "gate": gate, "kerb": kerb, "chimney": chimney, "tower": tower}[kind](kit, **parameters)
    kit.collide((0, 0, 0), (0.1, 0.01, 0.02))


def seed(text):
    return sum(ord(c) * (n + 3) for n, c in enumerate(text))


def face(kit, stone, along, up, holes, triangles, shift=0.0, z=0.0, step=STEP):
    import numpy as np
    from propgen import relief, stonework
    stones = relief.Relief(kit, stone, DEPTH)
    stonework.pierced(stones, along, up, holes, step, lambda s, y: np.stack([s, y, np.full(s.shape, z)], -1), [0.0, 0.0, -1.0], shift)
    stones.cut([triangles, int(triangles * 0.4), int(triangles * 0.12)], "wall")


def quoins(kit, x, inwards, height, stone="street_dressed", z=0.0):
    """A house's corner: dressed blocks, long and short, `inwards` (1 or -1) from x."""
    y, n = 0.0, 0
    while y < height - 0.05:
        h = min((0.42, 0.36, 0.45)[n % 3], height - y)
        wide = 0.38 if n % 2 else 0.24
        kit.block((x + inwards * wide / 2, y + h / 2, z + 0.055), (wide - 0.004, h - 0.008, 0.15), stone, bevel=0.014, name="quoin")
        y, n = y + h, n + 1


def doorway(kit, x):
    """Dressed jambs as deep as the doorway, an oak lintel, a worn threshold flush with the pavement."""
    w, h = kit_wall.DOOR
    for side in (-1, 1):
        y, n = 0.0, 0
        while y < h - 0.05:
            tall = min((0.46, 0.4, 0.5)[n % 3], h - y)
            wide = 0.3 if n % 2 else 0.2
            kit.block((x + side * (w / 2 + wide / 2 - 0.03), y + tall / 2, 0.14), (wide, tall - 0.008, 0.3), "street_dressed", bevel=0.014, name="jamb")
            y, n = y + tall, n + 1
    kit.block((x, h + 0.11, 0.13), (w + 0.62, 0.23, 0.32), "beam_oak", rotate=(0, 0, 0.5), bevel=0.018, name="lintel")


def house(kit, bays, stone, pane="glass"):
    from propgen import stonework
    half = BAY * len(bays) / 2
    w, h, sill = kit_wall.WINDOW
    dw, dh = kit_wall.DOOR
    holes, openings = [], []
    for n, kind in enumerate(bays):
        x = -half + BAY * (n + 0.5)
        openings.append((kind, x))
        if kind == "window":
            holes.append((x - w / 2, sill, x + w / 2, sill + h))
        elif kind == "door":
            holes.append((x - dw / 2, -1.0, x + dw / 2, dh))
    face(kit, stone, (-half, half), (-0.05, HEIGHT + 0.02), holes, 7500, shift=(seed("".join(bays) + stone + pane) % 13) / 10)
    for kind, x in openings:
        if kind == "window":
            stonework.leaded_window(kit, x, 0.0, -1.0, kit_wall.WINDOW, REVEAL, "street_dressed", pane, proud=0.012)
            kit.block((x, sill + h + 0.08, 0.05), (w + 0.42, 0.16, 0.14), "beam_oak", rotate=(0, 0, -0.5), bevel=0.014, name="lintel")
        elif kind == "door":
            doorway(kit, x)
    for side in (-1, 1):
        quoins(kit, side * half, -side, HEIGHT)
    for x in (-half + 0.3, 0.0, half - 0.3):
        brace(kit, x)


def brace(kit, x):
    """What carries the jetty: a post on a stone corbel against the wall, a curved oak brace out to the beam."""
    out = JETTY - 0.03
    kit.prism([(-0.02, 0.0), (0.1, 0.0), (0.17, 0.2), (-0.02, 0.2)], 0.2, "street_dressed", rotate=(0, 90, 0), at=(x, 2.95, 0), bevel=0.012, name="corbel")
    kit.block((x, 3.56, -0.07), (0.16, 0.86, 0.16), "beam_oak", bevel=0.012, name="post")
    points = [(-0.12, 3.3), (-0.19, 3.58), (-out, 3.99)]
    for (z0, y0), (z1, y1) in zip(points, points[1:]):
        long, turn = math.hypot(z1 - z0, y1 - y0) + 0.05, math.degrees(math.atan2(z1 - z0, y1 - y0))
        kit.block((x, (y0 + y1) / 2, (z0 + z1) / 2), (0.12, long, 0.13), "beam_oak", rotate=(turn, 0, 0), bevel=0.012, name="brace")


def front(kit, length, height, window, stone):
    from propgen import stonework
    w, h, sill = kit_wall.WINDOW
    face(kit, stone, (-length / 2, length / 2), (-0.05, height + 0.02), [(window - w / 2, sill, window + w / 2, sill + h)], 5600, shift=0.4)
    stonework.leaded_window(kit, window, 0.0, -1.0, kit_wall.WINDOW, REVEAL, "street_dressed", "glass", proud=0.012)
    kit.block((window, sill + h + 0.08, 0.05), (w + 0.42, 0.16, 0.14), "beam_oak", bevel=0.014, name="lintel")
    quoins(kit, -length / 2, 1, height)


def yard(kit, length, height, stone):
    """The churchyard's wall: a sloped coping of single stones, iron spikes in it."""
    face(kit, stone, (-length / 2 - 0.05, length / 2 + 0.05), (-0.05, height + 0.02), [], 3000, shift=0.9)
    count = 5
    for n in range(count):
        wide = length / count
        x = -length / 2 + wide * (n + 0.5)
        kit.prism([(-0.31, 0.0), (0.31, 0.0), (0.27, 0.1), (0.0, 0.2), (-0.27, 0.1)], wide - 0.012, "street_dressed", rotate=(0, 90, 0), at=(x, height, 0.22), bevel=0.012,
                  name="coping")
    for n in range(12):
        x = -length / 2 + length * (n + 0.5) / 12
        kit.block((x, height + 0.36, 0.22), (0.022, 0.4, 0.022), "cast_iron", rotate=(0, 45, 0), lods=(0, 1), name="spike")


def gate(kit, length, height, stone):
    """The gate at the lane's south end round the kit's passage arch: a wall to the roofs, merlons on it, the arch barred by an
    iron grille with the dark behind it."""
    from families import arch
    face(kit, stone, (-length / 2 - 0.05, length / 2 + 0.05), (-0.05, height), [(-arch_half(), -1.0, arch_half(), arch.HEIGHT - 0.02)], 7000, shift=0.2)
    kit.block((0, height + 0.05, 0.25), (length, 0.14, 0.62), "street_dressed", bevel=0.02, name="string")
    for n in range(5):
        x = -length / 2 + length * (n + 0.5) / 5
        kit.block((x, height + 0.47, 0.25), (0.78, 0.72, 0.42), stone, bevel=0.02, name="merlon")
        kit.block((x, height + 0.86, 0.25), (0.86, 0.08, 0.5), "street_dressed", bevel=0.014, name="cap")
    span, rise = 1.24, 3.05
    kit.block((0, rise / 2, 0.5), (2 * span + 0.5, rise, 0.02), "pitch", name="dark")
    for n in range(9):
        x = -span + 0.12 + (2 * span - 0.24) * n / 8
        kit.block((x, rise / 2, 0.32), (0.04, rise, 0.04), "cast_iron", rotate=(0, 45, 0), lods=(0, 1), name="bar")
    for y in (0.35, 1.05, 1.75, 2.45):
        kit.block((0, y, 0.32), (2 * span, 0.05, 0.03), "cast_iron", lods=(0, 1), name="rail")


def arch_half():
    from families import arch
    return arch.VARIANTS["passage"]["length"] / 2 - 0.03


def kerb(kit, length):
    """Kerbstones, none quite in line with the next."""
    import random
    r = random.Random(7)
    x = -length / 2
    while x < length / 2 - 0.05:
        long = min(r.uniform(0.55, 0.95), length / 2 - x)
        long = length / 2 - x if length / 2 - x - long < 0.35 else long
        kit.block((x + long / 2, 0.004, r.uniform(-0.008, 0.008)), (long - 0.012, 0.1 + r.uniform(-0.012, 0.012), 0.17), "street_dressed",
                  rotate=(r.uniform(-1.5, 1.5), r.uniform(-0.5, 0.5), 0), bevel=0.016, lods=(0,), name="kerb")
        x += long
    kit.block((0, 0.0, 0), (length, 0.1, 0.16), "street_dressed", lods=(1, 2), name="kerb")


def chimney(kit):
    """A stack through the roof: rubble, two courses of dressed stone at its head, two clay pots. Its foot is in the roof."""
    kit.block((0, 1.7, 0), (0.7, 3.4, 0.9), "street_rubble_dark", bevel=0.02, name="stack")
    kit.block((0, 3.44, 0), (0.8, 0.12, 1.0), "street_dressed", bevel=0.014, name="course")
    kit.block((0, 3.56, 0), (0.88, 0.12, 1.08), "street_dressed", bevel=0.014, name="cap")
    for z in (-0.24, 0.24):
        kit.block((0, 3.82, z), (0.22, 0.42, 0.22), "clay", rotate=(0, 20, 0), bevel=0.03, name="pot")


def tower(kit, side, height):
    """The church's tower: buttressed corners, string courses, tall belfry openings, a battlement with pinnacles. Seen through
    the fog, never near."""
    half = side / 2
    stone, trim = "street_rubble_dark", "street_dressed"
    kit.block((0, height / 2, 0), (side, height, side), stone, name="tower")
    for x in (-1, 1):
        for z in (-1, 1):
            for low, high, out in ((0.0, height * 0.42, 1.0), (height * 0.42, height * 0.74, 0.7), (height * 0.74, height, 0.42)):
                kit.block((x * (half - 0.1 + out / 2), (low + high) / 2, z * (half - 0.75)), (out + 0.2, high - low, 1.1), stone, lods=(0, 1), name="buttress")
                kit.block((x * (half - 0.75), (low + high) / 2, z * (half - 0.1 + out / 2)), (1.1, high - low, out + 0.2), stone, lods=(0, 1), name="buttress")
            px, pz = x * (half - 0.1), z * (half - 0.1)
            kit.block((px, height + 1.1, pz), (0.95, 2.4, 0.95), trim, name="pinnacle")
            foot = [(px + a * 0.55, height + 2.3, pz + b * 0.55) for a, b in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
            for n in range(4):
                kit.polygon([foot[n], foot[(n + 1) % 4], (px, height + 4.7, pz)], trim, name="spire")
    for y in (height * 0.42, height * 0.7, height - 0.1):
        kit.block((0, y, 0), (side + 0.5, 0.35, side + 0.5), trim, lods=(0, 1), name="string")
    for turn in (0, 1):
        for sign in (-1, 1):
            for n in range(4):  # the battlement
                along = -half + 1.35 + (side - 2.7) * n / 3
                at, size = ((along, height + 0.75, sign * (half + 0.05)), (0.95, 1.4, 0.4)) if not turn else ((sign * (half + 0.05), height + 0.75, along), (0.4, 1.4, 0.95))
                kit.block(at, size, stone, lods=(0, 1), name="merlon")
            for along in (-1.25, 1.25):  # the belfry's openings, louvres in them
                at = lambda y, out: (along, y, sign * (half + out)) if not turn else (sign * (half + out), y, along)
                size = lambda w, h, d: (w, h, d) if not turn else (d, h, w)
                kit.block(at(height * 0.84, 0.02), size(1.15, 4.4, 0.06), "pitch", lods=(0, 1), name="belfry")
                for k in range(7):
                    kit.block(at(height * 0.84 - 1.8 + 0.6 * k, 0.07), size(1.15, 0.1, 0.12), stone, lods=(0,), name="louvre")
                kit.block(at(height * 0.84 + 2.35, 0.1), size(1.5, 0.3, 0.3), trim, lods=(0,), name="hood")
