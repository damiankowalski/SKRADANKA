"""The manor from outside, with real relief (propgen/relief.py): the ground storey of its four fronts in rubble under a
course of dressed stone, the corner stones up to the cornice (`front_*`, over `manor.py`'s plan, whose fronts keep the
plaster above, the frames and the cornices); the grounds' walls in modules with a pier at each joint (`wall_*`), the gate's
piers, the low walls of the garden and of the ruined well house. A wall runs along X, facing -Z, the pivot in
the middle of its foot. The relief only goes into the wall: what bodies meet, the level's plain boxes, lies on the
stones' faces."""

FAMILY = "manor_grounds"
BUDGET = "masonry"
SHARED = True
ENGINE = "blender"
KIT = ("relief.py", "stonework.py", "shape.py", "../families/manor.py")
PIVOT = "floor"

STEP = 0.035            # metres between samples
RUBBLE, GARDEN, DRESSED = "front_rubble", "garden_rubble", "grounds_dressed"
MODULE = 5.2            # a garden wall's module; the scene stretches it a little to fit a side
WALL = (4.0, 0.4)       # the garden walls' height and thickness, as the level's boxes
PIER = 0.62
PROUD = 0.045           # the piers and corner stones stand out by
FRONT_DEPTH = 0.05
VARIANTS = {
    **{f"front_{side}": {"kind": "front", "side": side} for side in ("south", "north", "west", "east")},
    "wall_a": {"kind": "module", "shift": 0.0}, "wall_b": {"kind": "module", "shift": 0.62}, "wall_c": {"kind": "module", "shift": 1.13},
    "gate_pier": {"kind": "gate_pier", "width": 0.7, "height": 4.5},
    "low_wall": {"kind": "low", "length": 1.45, "height": 1.25, "coping": True},
    "well_side": {"kind": "low", "length": 6.4, "height": 1.2, "coping": False},
    "well_end": {"kind": "low", "length": 2.6, "height": 1.3, "coping": False},
}


def build(kit, kind, **parameters):
    {"front": front, "module": module, "gate_pier": gate_pier, "low": low}[kind](kit, **parameters)
    kit.collide((0, 0, 0), (0.5, 0.01, 0.02))


def sheet(kit, material, depth, along, up, holes, triangles, z=0.0, facing=-1.0, shift=0.0):
    import numpy as np
    from propgen import relief, stonework
    stones = relief.Relief(kit, material, depth)
    stonework.pierced(stones, along, up, holes, STEP, lambda s, y: np.stack([s, y, np.full(s.shape, z)], -1), [0.0, 0.0, facing], shift)
    stones.cut([triangles, int(triangles * 0.4), int(triangles * 0.12)], "wall")


def origin(manor, side):
    """A front's pivot on the plan (x, z): the wall's middle, half its depth (the long fronts' corner stones reach round
    the corner) behind its face."""
    axis, line, out = manor.SIDES[side]
    across, along = line + out * (manor.INNER - (0.2575 if axis == "z" else 0.015)), 65.0 if axis == "z" else 0.0
    return (across, along) if axis == "x" else (along, across)


def front(kit, side):
    import numpy as np
    from families import manor
    from propgen import relief, stonework
    axis, line, out = manor.SIDES[side]
    a, b = (manor.HOUSE[0], manor.HOUSE[2]) if axis == "z" else (manor.HOUSE[1], manor.HOUSE[3])
    a, b = a - manor.INNER, b + manor.INNER
    ox, oz = origin(manor, side)
    middle, at = (a + b) / 2, line + out * manor.INNER
    doors = manor.holes_on(axis, line, manor.GROUND_OPENINGS)
    w, h, sill = manor.WINDOW
    holes = [(s - width / 2, -1.0, s + width / 2, top) for s, width, top in doors]
    holes += [(s - w / 2, sill, s + w / 2, sill + h) for s in manor.WINDOWS[side][0]]

    def place(s, y):
        flat = np.full(s.shape, at)
        return np.stack([flat - ox, y, s - oz] if axis == "x" else [s - ox, y, flat - oz], -1)

    stones = relief.Relief(kit, RUBBLE, FRONT_DEPTH)
    stonework.pierced(stones, (a, b), (-0.05, manor.BAND[0] + 0.05), holes, STEP, place, [out, 0.0, 0.0] if axis == "x" else [0.0, 0.0, out],
                      {"south": 0.0, "north": 0.5, "west": 0.9, "east": 1.2}[side], fade_ends=True)
    full = int((b - a) * 300)
    stones.cut([full, int(full * 0.4), int(full * 0.12)], "wall")

    def stone(along, low, high, long, deep, proud, name):
        """A dressed block in the wall's face, `long` metres around `along`, `proud` out of it."""
        across = at + out * (proud - deep / 2)
        centre, size = ((across - ox, (low + high) / 2, along - oz), (deep, high - low, long)) if axis == "x" else ((along - ox, (low + high) / 2, across - oz), (long, high - low, deep))
        kit.block(centre, size, DRESSED, bevel=0.014, lods=(0, 1), name=name)

    # The plinth's course, stone by stone between the doors.
    gaps = [(s - width / 2 - (0.32 if width > 2 else 0.2), s + width / 2 + (0.32 if width > 2 else 0.2)) for s, width, _ in doors]
    for low, high in manor.spans(a, b, gaps):
        count = max(1, round((high - low) / 0.95))
        for n in range(count):
            wide = (high - low) / count
            stone(low + wide * (n + 0.5), manor.PLINTH, manor.PLINTH + 0.14, wide - 0.008, 0.14, 0.055 if axis == "x" else 0.06, "plinth")
    # The corner stones, long and short, seen on both sides of the corner: the long fronts carry them.
    if axis == "z":
        for end, inwards in ((a, 1), (b, -1)):
            y, n = 0.0, 0
            while y < manor.CORNICE[0] - 0.05:
                top = min(y + (0.4, 0.34, 0.43)[n % 3], manor.CORNICE[0])
                long, deep = (0.62, 0.36) if n % 2 else (0.36, 0.62)
                stone(end - inwards * PROUD + inwards * long / 2, y + 0.004, top - 0.004, long, deep, PROUD, "quoin")
                y, n = top, n + 1


def coping(kit, length, height, width, z, count, lods=(0, 1, 2)):
    """A sloped coping of single stones."""
    half = width / 2
    for n in range(count):
        wide = length / count
        kit.prism([(-half, 0.0), (half, 0.0), (half - 0.03, 0.09), (0.0, 0.17), (-half + 0.03, 0.09)], wide - 0.01, DRESSED, rotate=(0, 90, 0),
                  at=(-length / 2 + wide * (n + 0.5), height, z), bevel=0.012, lods=lods, name="coping")


def module(kit, shift):
    height, thick = WALL
    sheet(kit, GARDEN, 0.06, (-MODULE / 2, MODULE / 2), (-0.05, height + 0.02), [], 2900, z=-thick / 2, shift=shift)
    kit.block((0, height / 2, 0.04), (MODULE, height, thick - 0.08), GARDEN, name="back")
    coping(kit, MODULE, height, 0.62, 0.0, 7, (0, 1))
    kit.block((0, height + 0.07, 0), (MODULE, 0.14, 0.6), DRESSED, lods=(2,), name="coping")
    # The pier over the joint with the module before.
    y, n = 0.0, 0
    while y < height - 0.05:
        top = min(y + (0.46, 0.38, 0.5)[(n + round(shift * 3)) % 3], height)
        wide = PIER if n % 2 else PIER - 0.14
        kit.block((-MODULE / 2, (y + top) / 2, 0.12 - PROUD - thick / 2), (wide, top - y - 0.008, 0.24), DRESSED, bevel=0.016, lods=(0, 1), name="pier")
        y, n = top, n + 1


def gate_pier(kit, width, height):
    y, n = 0.0, 0
    kit.block((0, 0.16, 0), (width + 0.12, 0.32, width + 0.12), DRESSED, bevel=0.025, name="foot")
    y = 0.32
    while y < height - 0.05:
        top = min(y + (0.44, 0.38, 0.5)[n % 3], height)
        grow = 0.0 if n % 2 else -0.03
        kit.block((0, (y + top) / 2, 0), (width + grow, top - y - 0.008, width + grow), DRESSED, bevel=0.018, lods=(0, 1), name="course")
        y, n = top, n + 1
    kit.block((0, height / 2, 0), (width, height, width), DRESSED, lods=(2,), name="course")
    kit.block((0, height + 0.07, 0), (width + 0.22, 0.14, width + 0.22), DRESSED, bevel=0.025, name="cap")
    half = (width + 0.1) / 2
    foot = [(x * half, height + 0.14, z * half) for x, z in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
    for n in range(4):
        kit.polygon([foot[n], foot[(n + 1) % 4], (0, height + 0.5, 0)], DRESSED, name="cap")
    kit.block((0, height + 0.5, 0), (0.24, 0.24, 0.24), DRESSED, rotate=(0, 45, 0), bevel=0.07, name="ball")


def low(kit, length, height, coping):
    """A low wall seen from both sides, about its middle; a ruin has loose stones along its top."""
    thick = 0.3
    count = int(length * 420 + 300)
    top = height if coping else height - 0.06
    for facing in (-1.0, 1.0):
        sheet(kit, GARDEN, 0.045, (-length / 2, length / 2), (-0.05, top + 0.01), [], count, z=facing * thick / 2, facing=facing, shift=0.3 * facing)
    kit.block((0, top / 2, 0), (length - 0.02, top, thick - 0.1), GARDEN, lods=(0, 1), name="core")
    for end in (-1, 1):
        y, n = 0.0, 0
        while y < top - 0.05:
            up = min(y + (0.32, 0.4, 0.28)[n % 3], top)
            long = 0.34 if n % 2 else 0.2
            kit.block((end * (length / 2 - long / 2 + 0.004), (y + up) / 2, 0), (long, up - y - 0.008, thick + 0.016), DRESSED, bevel=0.016, lods=(0, 1), name="end")
            y, n = up, n + 1
    if coping:
        globals()["coping"](kit, length + 0.08, height, 0.42, 0.0, 3)
        return
    import random
    r = random.Random(int(length * 10))
    x = -length / 2
    while x < length / 2 - 0.1:
        long = min(r.uniform(0.22, 0.48), length / 2 - x)
        tall = r.uniform(0.07, 0.13)
        kit.block((x + long / 2, top + tall / 2 - 0.02, r.uniform(-0.02, 0.02)), (long - 0.01, tall, thick - r.uniform(0.0, 0.07)), GARDEN,
                  rotate=(0, r.uniform(-5, 5), r.uniform(-3, 3)), bevel=0.018, name="stone")
        x += long
