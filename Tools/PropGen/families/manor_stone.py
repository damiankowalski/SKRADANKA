"""The manor's ground-floor stonework with real relief (propgen/relief.py): the hall's dressed courses and the kitchen's
limewashed rubble. The plan, the doors and the windows are `manor.py`'s, whose shells leave these walls out (`RELIEF`) and
keep the frames, the skirtings and the cornices. The relief only goes into the wall: what bodies meet, the level's plain
boxes, lies on the stones' faces."""

FAMILY = "manor_stone"
BUDGET = "masonry"
SHARED = True
ENGINE = "blender"
KIT = ("relief.py", "stonework.py", "shape.py", "../families/manor.py")
PIVOT = "floor"

STEP = 0.03     # metres between samples
LAP = 0.1       # a wall runs on behind its neighbours and the ceiling: no gap where two reliefs meet
# A room's stone, the relief's depth, triangles a metre of wall.
STONES = {"Hall": ("hall_stone", 0.035, 640), "Kitchen": ("kitchen_stone", 0.045, 700)}
WALLS = ("west", "east", "north", "south")
VARIANTS = {f"{room.lower()}_{wall}": {"room": room, "wall": wall} for room in STONES for wall in WALLS}


def run_of(manor, room, wall):
    """The wall as `manor.runs` has it: (axis, line, facing, from, to)."""
    axis, facing = {"west": ("x", 1), "east": ("x", -1), "north": ("z", 1), "south": ("z", -1)}[wall]
    return next(r for r in manor.runs(manor.GROUND[room]) if r[0] == axis and r[2] == facing)


def origin(manor, room, wall):
    """The pivot's place on the plan (x, z): the wall's middle, half the relief behind its face."""
    axis, line, facing, a, b = run_of(manor, room, wall)
    across, along = line + facing * (manor.INNER - STONES[room][1] / 2), (a + b) / 2
    return (across, along) if axis == "x" else (along, across)


def build(kit, room, wall):
    import numpy as np
    from families import manor
    from propgen import relief, stonework
    material, depth, share = STONES[room]
    axis, line, facing, a, b = run_of(manor, room, wall)
    ox, oz = origin(manor, room, wall)
    at = line + facing * manor.INNER
    holes = [(s - w / 2, -1.0, s + w / 2, top) for s, w, top in manor.holes_on(axis, line, manor.GROUND_OPENINGS) if a < s < b]
    side = manor.side_of(axis, line)
    w, h, sill = manor.WINDOW
    holes += [(s - w / 2, sill, s + w / 2, sill + h) for s in (manor.WINDOWS[side][0] if side else ()) if a < s < b]

    def place(s, y):
        flat = np.full(s.shape, at)
        return np.stack([flat - ox, y, s - oz] if axis == "x" else [s - ox, y, flat - oz], -1)

    stones = relief.Relief(kit, material, depth)
    # Each wall starts elsewhere in the sheet, so no two show the same stones across the room.
    stonework.pierced(stones, (a - LAP, b + LAP), (-0.05, manor.CLEAR[0] + 0.05), holes, STEP, place,
                      [facing, 0.0, 0.0] if axis == "x" else [0.0, 0.0, facing], WALLS.index(wall) * 0.55)
    full = int((b - a) * share)
    stones.cut([full, int(full * 0.4), int(full * 0.12)], "wall")
    kit.collide((0, 0, 0), (0.5, 0.01, 0.02))
