"""The stonework of the duel's rooms with real relief (propgen/relief.py), as manor_stone.py's: the plan, the doorways and the windows
are families/duel.py's, whose rooms leave these walls out (`RELIEF`). The relief only goes into the wall: what bodies meet, the level's
plain boxes, lies on the stones' faces."""

FAMILY = "duel_stone"
BUDGET = "masonry"
SHARED = True
ENGINE = "blender"
KIT = ("relief.py", "stonework.py", "shape.py", "../families/manor.py", "../families/duel.py")
PIVOT = "floor"

STEP = 0.03     # metres between samples
LAP = 0.1       # a wall runs on behind its neighbours and the ceiling: no gap where two reliefs meet
DEPTH, SHARE = 0.04, 620  # the relief's depth; triangles a metre of wall
ROOMS = ("Hall", "Kitchen", "Courtyard", "Cellar", "Chapel")
WALLS = ("west", "east", "north", "south")
VARIANTS = {f"{room.lower()}_{wall}": {"room": room, "wall": wall} for room in ROOMS for wall in WALLS}


def run_of(duel, room, wall):
    return duel.runs(room)[WALLS.index(wall)]


def origin(duel, room, wall):
    """The pivot's place on the plan (x, z): the wall's middle, half the relief behind its face."""
    axis, line, facing, a, b = run_of(duel, room, wall)
    across, along = line + facing * (duel.INNER - DEPTH / 2), (a + b) / 2
    return (across, along) if axis == "x" else (along, across)


def build(kit, room, wall):
    import numpy as np
    from families import duel
    from propgen import relief, stonework
    axis, line, facing, a, b = run_of(duel, room, wall)
    ox, oz = origin(duel, room, wall)
    at = line + facing * duel.INNER
    holes = [(s0, -1.0 if low == 0 else low, s1, top) for s0, s1, low, top in duel.doorways(axis, line, a, b) + duel.panes(axis, line, a, b)]

    def place(s, y):
        flat = np.full(s.shape, at)
        return np.stack([flat - ox, y, s - oz] if axis == "x" else [s - ox, y, flat - oz], -1)

    stones = relief.Relief(kit, duel.STYLES[room]["wall"], DEPTH)
    # Each wall starts elsewhere in the sheet, so no two show the same stones across the room.
    stonework.pierced(stones, (a - LAP, b + LAP), (-0.05, duel.HEIGHTS[room] + 0.05), holes, STEP, place,
                      [facing, 0.0, 0.0] if axis == "x" else [0.0, 0.0, facing], WALLS.index(wall) * 0.55 + ROOMS.index(room) * 0.31)
    full = int((b - a) * SHARE)
    stones.cut([full, int(full * 0.4), int(full * 0.12)], "wall")
    kit.collide((0, 0, 0), (0.5, 0.01, 0.02))
