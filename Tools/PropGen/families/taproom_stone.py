"""The tavern hall's stonework (Tools/BuildDemoProject.py, `tavern_shell`): its four walls with real relief
(propgen/relief.py), the windows let into their thickness, the hearth of single dressed stones with its
tapering breast (its mantel and the windows' lintels are `taproom`'s oak). In the hall's own coordinates (`HALF`, `CEILING`, `DOOR`, `WINDOWS`; the scene's collision boxes come
from the same numbers), each piece moved to its pivot (`origin`). The relief only goes into the wall: what bodies meet, the
scene's plain boxes, lies on the stones' faces."""

import math

FAMILY = "taproom_stone"
BUDGET = "masonry"
SHARED = True
ENGINE = "blender"
KIT = ("relief.py", "stonework.py")
PIVOT = "floor"

HALF = (6.0, 4.5)            # the hall's inner half sizes: its walls' room faces
CEILING = 3.85
DOOR = (-4.2, 1.4, 2.2)      # in the south wall: its middle, width, height
WINDOW = (0.9, 1.05, 1.22)   # an opening's width, height, sill
WINDOWS = {"north": (2.4,), "south": (-0.9,)}
REVEAL = 0.24                # how deep the panes lie in the wall
STEP, DEPTH = 0.03, 0.05     # metres between samples; the relief's depth
LAP = 0.1                    # a wall runs on behind its neighbours and the ceiling: no gap where two reliefs meet
BREAST = (0.95, 0.68, 0.34, 0.2)  # the chimney breast's half width at the mantel and the ceiling, its depth at both
MANTEL = 1.54                # the shelf's top
FIREBOX = (0.65, 1.28, 0.6)  # half width, height, depth into the room
VARIANTS = {name: {"piece": name} for name in ("north", "south", "west", "east", "hearth")}


def origin(piece):
    """The pivot's place in the hall (x, z)."""
    hx, hz = HALF
    return {"north": (0.0, -hz - 0.09), "south": (0.0, hz + 0.09), "west": (-hx - DEPTH / 2, 0.0), "east": (hx + DEPTH / 2, 0.0),
            "hearth": (0.0, -hz + 0.5)}[piece]


def holes(piece):
    """The openings in a wall: (left, bottom, right, top)."""
    out = [(x - WINDOW[0] / 2, WINDOW[2], x + WINDOW[0] / 2, WINDOW[2] + WINDOW[1]) for x in WINDOWS.get(piece, ())]
    if piece == "south":
        out.append((DOOR[0] - DOOR[1] / 2, -1.0, DOOR[0] + DOOR[1] / 2, DOOR[2]))
    if piece == "north":
        out.append((-FIREBOX[0], -1.0, FIREBOX[0], FIREBOX[1]))
    return out


def build(kit, piece):
    if piece == "hearth":
        hearth(kit)
    else:
        wall(kit, piece)
    kit.collide((0, 0, 0), (0.5, 0.01, 0.02))


def wall(kit, piece):
    import numpy as np
    from propgen import relief, stonework
    hx, hz = HALF
    ox, oz = origin(piece)
    along_x = piece in ("north", "south")
    half, facing = (hx if along_x else hz), (1.0 if piece in ("north", "west") else -1.0)
    line = {"north": -hz, "south": hz, "west": -hx, "east": hx}[piece]

    def place(s, y):
        flat = np.full(s.shape, line)
        return np.stack([s - ox, y, flat - oz] if along_x else [flat - ox, y, s - oz], -1)

    stones = relief.Relief(kit, "tavern_stone", DEPTH)
    # Each wall starts elsewhere in the sheet, so no two show the same stones across the room.
    stonework.pierced(stones, (-half - LAP, half + LAP), (-LAP / 2, CEILING + LAP), holes(piece), STEP, place,
                      [0.0, 0.0, facing] if along_x else [facing, 0.0, 0.0], {"north": 0.0, "south": 0.55, "west": 1.1, "east": 0.3}[piece])
    share = {"north": 9000, "south": 7500, "west": 7500, "east": 7500}[piece]
    stones.cut([share, int(share * 0.4), int(share * 0.12)], "wall")
    for x in WINDOWS.get(piece, ()):
        stonework.leaded_window(kit, x - ox, line - oz, facing, WINDOW, REVEAL, "hearth_stone", "night_pane")


def hearth(kit):
    import numpy as np
    from propgen import relief
    ox, oz = origin("hearth")
    back = -HALF[1] - oz  # the wall's face
    half, top, deep = FIREBOX
    # The hearthstone: four flags. The jambs: courses of dressed blocks, bonded.
    for k, (x0, x1) in enumerate(((-1.22, -0.5), (-0.5, 0.18), (0.18, 0.7), (0.7, 1.22))):
        kit.block(((x0 + x1) / 2, 0.058, back + 0.55), (x1 - x0 - 0.008, 0.116 + 0.004 * (k % 2), 1.12), "hearth_stone", bevel=0.016, name="hearthstone")
    heights = (0.12, 0.42, 0.68, 0.98, top + 0.02)
    for side in (-1, 1):
        for k, (y0, y1) in enumerate(zip(heights, heights[1:])):
            wide, thick = (0.42, 0.70) if k % 2 == 0 else (0.36, 0.665)
            kit.block((side * (half + wide / 2), (y0 + y1) / 2, back + thick / 2), (wide, y1 - y0 - 0.007, thick), "hearth_stone", bevel=0.018, name="jamb")
    # The firebox: sooted stones, its cheeks closing in towards the back.
    soot = relief.Relief(kit, "soot_stone", 0.035)
    inner, rear = half - 0.14, back + 0.02
    t = np.linspace(0, 1, 26)[None, :]
    y = np.linspace(0.1, top + 0.02, 42)[:, None]
    s, up = np.broadcast_arrays(-inner + 2 * inner * t, y)
    soot.sheet(np.stack([s, up, np.full(s.shape, rear)], -1), np.array([0.0, 0.0, 1.0]) * np.ones(s.shape + (1,)), np.stack([s, up], -1))
    for side in (-1, 1):
        run = np.linspace(0, 1, 20)[None, :]
        c, up = np.broadcast_arrays(run, y)
        x, z = side * (inner + (half - inner) * c), rear + (deep - 0.02) * c
        n = np.array([-side * deep, 0.0, half - inner])
        soot.sheet(np.stack([x, up, z], -1), n / np.linalg.norm(n) * np.ones(x.shape + (1,)), np.stack([z + 0.4 * side, up], -1))
    soot.cut([1500, 600, 180], "firebox")
    kit.block((0, top + 0.005, back + 0.33), (2 * half, 0.02, 0.66), "pitch", name="throat")
    # The breast, tapering up to the ceiling.
    stones = relief.Relief(kit, "tavern_stone", 0.045)
    w0, w1, d0, d1 = BREAST
    rows = max(2, int((CEILING - MANTEL) / STEP))
    v = np.linspace(0, 1, rows + 1)[:, None]
    up = MANTEL - 0.02 + (CEILING + 0.02 - MANTEL + 0.02) * v
    wide, out = w0 + (w1 - w0) * v, d0 + (d1 - d0) * v
    u = np.linspace(-1, 1, int(2 * w0 / STEP) + 1)[None, :]
    x, high, z = np.broadcast_arrays(u * wide, up, back + out)
    edge = relief.smooth((1 - np.abs(u)) * wide / 0.05)
    tilt = np.array([0.0, (d0 - d1), CEILING - MANTEL])
    stones.sheet(np.stack([x, high, z], -1), tilt / np.linalg.norm(tilt) * np.ones(x.shape + (1,)), np.stack([x, high], -1), np.broadcast_to(edge, x.shape))
    for side in (-1, 1):
        c = np.linspace(0, 1, int(d0 / STEP) + 2)[None, :]
        x, high, z = np.broadcast_arrays(side * wide, up, back - 0.02 + (out + 0.02) * c)
        n = np.array([side * (CEILING - MANTEL), w0 - w1, 0.0])
        fade = relief.smooth((1 - c) * out / 0.05)
        stones.sheet(np.stack([x, high, z], -1), n / np.linalg.norm(n) * np.ones(x.shape + (1,)), np.stack([z + side * 0.7, high], -1), np.broadcast_to(fade, x.shape))
    stones.cut([2600, 1000, 300], "breast")
