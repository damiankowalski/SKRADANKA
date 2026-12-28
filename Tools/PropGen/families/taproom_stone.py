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
KIT = ("relief.py",)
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


def samples(low, high, cuts):
    """Places from low to high, STEP apart, that hit every cut."""
    import numpy as np
    marks = sorted({low, high, *(c for c in cuts if low < c < high)})
    runs = [np.linspace(a, b, max(2, int(math.ceil((b - a) / STEP)) + 1)) for a, b in zip(marks, marks[1:])]
    return np.unique(np.round(np.concatenate(runs), 6))


def wall(kit, piece):
    import numpy as np
    from propgen import relief
    hx, hz = HALF
    ox, oz = origin(piece)
    along_x = piece in ("north", "south")
    half, facing = (hx if along_x else hz), (1.0 if piece in ("north", "west") else -1.0)
    line = {"north": -hz, "south": hz, "west": -hx, "east": hx}[piece]
    cut = holes(piece)
    s = samples(-half - LAP, half + LAP, [e for h in cut for e in (h[0], h[2])])
    y = samples(-LAP / 2, CEILING + LAP, [e for h in cut for e in (h[1], h[3])])
    s, y = np.meshgrid(s, y)
    fade, inside = np.ones(s.shape), np.zeros(s.shape, dtype=bool)
    for x0, y0, x1, y1 in cut:
        away = np.hypot(np.maximum(np.maximum(x0 - s, s - x1), 0.0), np.maximum(np.maximum(y0 - y, y - y1), 0.0))
        fade = fade * relief.smooth(away / 0.06)
        inside |= (s > x0 + 1e-4) & (s < x1 - 1e-4) & (y > y0 + 1e-4) & (y < y1 - 1e-4)
    flat = np.full(s.shape, line)
    points = np.stack([s - ox, y, flat - oz] if along_x else [flat - ox, y, s - oz], -1)
    normal = np.array([0.0, 0.0, facing] if along_x else [facing, 0.0, 0.0]) * np.ones(s.shape + (1,))
    stones = relief.Relief(kit, "tavern_stone", DEPTH)
    # Each wall starts elsewhere in the sheet, so no two show the same stones across the room.
    shift = {"north": 0.0, "south": 0.55, "west": 1.1, "east": 0.3}[piece]
    stones.sheet(points, normal, np.stack([s + shift, y], -1), fade)
    if cut:  # the triangles with a corner in an opening, and the slivers that span its edge's corner
        gone = inside.ravel()
        middle = np.stack([s.ravel(), y.ravel()], -1)[stones.faces[-1]].mean(axis=1)
        within = np.zeros(len(middle), dtype=bool)
        for x0, y0, x1, y1 in cut:
            within |= (middle[:, 0] > x0) & (middle[:, 0] < x1) & (middle[:, 1] > y0) & (middle[:, 1] < y1)
        stones.faces[-1] = stones.faces[-1][~(gone[stones.faces[-1]].any(axis=1) | within)]
    share = {"north": 9000, "south": 7500, "west": 7500, "east": 7500}[piece]
    stones.cut([share, int(share * 0.4), int(share * 0.12)], "wall")
    for x in WINDOWS.get(piece, ()):
        window(kit, x - ox, line - oz, facing)


def window(kit, x, z, facing):
    """An opening through the wall: dressed stones round it, a sill; at the back leaded panes
    with the night behind them."""
    w, h, sill = WINDOW
    deep = REVEAL + 0.05
    at = z - facing * (deep / 2 - 0.02)
    courses = [(0.0, 0.36), (0.36, 0.68), (0.68, h)]
    for side in (-1, 1):
        for k, (y0, y1) in enumerate(courses):
            wide = 0.2 if k % 2 else 0.14
            kit.block((x + side * (w / 2 + wide / 2 - 0.012), sill + (y0 + y1) / 2, at), (wide, y1 - y0 - 0.006, deep), "hearth_stone", bevel=0.012, name="quoin")
    kit.block((x, sill - 0.045, at + facing * 0.03), (w + 0.34, 0.09, deep + 0.05), "hearth_stone", bevel=0.014, name="sill")
    back = z - facing * REVEAL
    kit.block((x, sill + h / 2, back), (w, h, 0.01), "night_pane", name="night")
    front = back + facing * 0.014
    for side in (-1, 1):
        kit.block((x + side * (w / 2 - 0.035), sill + h / 2, front), (0.05, h, 0.04), "beam_oak", lods=(0, 1), name="frame")
        kit.block((x, sill + h / 2 + side * (h / 2 - 0.03), front), (w - 0.1, 0.05, 0.04), "beam_oak", lods=(0, 1), name="frame")
    kit.block((x, sill + h / 2, front), (0.045, h, 0.045), "beam_oak", lods=(0, 1), name="mullion")
    # The lead between the panes, on the slant.
    for half in (-1, 1):
        middle, wide, tall = x + half * w / 4, w / 2 - 0.08, h - 0.1
        for turn in (-1, 1):
            for k in range(-3, 4):
                run = 0.19 * k
                # A bar at 55 degrees through (middle, middle + run), cut to the light's rectangle.
                slope = math.tan(math.radians(55)) * turn
                ends = []
                for u in (-wide / 2, wide / 2):
                    v = run * 1.45 + slope * u
                    v = max(-tall / 2, min(tall / 2, v))
                    ends.append(((v - run * 1.45) / slope, v))
                (u0, v0), (u1, v1) = ends
                length = math.hypot(u1 - u0, v1 - v0)
                if length > 0.05:
                    kit.block((middle + (u0 + u1) / 2, sill + h / 2 + (v0 + v1) / 2, back + facing * 0.008), (length, 0.008, 0.008), "cast_iron",
                              rotate=(0, 0, math.degrees(math.atan2(v1 - v0, u1 - u0))), lods=(0,), name="lead")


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
