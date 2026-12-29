"""Walls of relief stone with openings, and leaded windows let into them, inside Blender: what the tavern's hall
(families/taproom_stone.py) and the street's fronts (families/street_stone.py) share."""

import math

import numpy as np

from . import relief


def samples(low, high, cuts, step):
    """Places from low to high, `step` metres apart, that hit every cut."""
    marks = sorted({low, high, *(c for c in cuts if low < c < high)})
    runs = [np.linspace(a, b, max(2, int(math.ceil((b - a) / step)) + 1)) for a, b in zip(marks, marks[1:])]
    return np.unique(np.round(np.concatenate(runs), 6))


def pierced(stones, along, up, holes, step, place, normal, shift=0.0, fade_ends=False):
    """A wall's sheet in `stones` (a Relief): `along` and `up` its ranges, `holes` its openings (left, bottom, right, top),
    at whose edges the relief fades out. `place(s, y)` gives the points, `normal` the way it faces; `shift` starts the
    texture elsewhere. `fade_ends`: the relief fades out at both ends too (a corner in the open)."""
    s = samples(along[0], along[1], [e for h in holes for e in (h[0], h[2])], step)
    y = samples(up[0], up[1], [e for h in holes for e in (h[1], h[3])], step)
    s, y = np.meshgrid(s, y)
    fade, inside = np.ones(s.shape), np.zeros(s.shape, dtype=bool)
    if fade_ends:
        fade = relief.smooth((s - along[0]) / 0.05) * relief.smooth((along[1] - s) / 0.05)
    for x0, y0, x1, y1 in holes:
        away = np.hypot(np.maximum(np.maximum(x0 - s, s - x1), 0.0), np.maximum(np.maximum(y0 - y, y - y1), 0.0))
        fade = fade * relief.smooth(away / 0.06)
        inside |= (s > x0 + 1e-4) & (s < x1 - 1e-4) & (y > y0 + 1e-4) & (y < y1 - 1e-4)
    before = stones.count
    stones.sheet(place(s, y), np.array(normal) * np.ones(s.shape + (1,)), np.stack([s + shift, y], -1), fade)
    if holes:  # the triangles with a corner in an opening, and the slivers that span its edge's corner
        gone, faces = inside.ravel(), stones.faces[-1] - before
        middle = np.stack([s.ravel(), y.ravel()], -1)[faces].mean(axis=1)
        within = np.zeros(len(middle), dtype=bool)
        for x0, y0, x1, y1 in holes:
            within |= (middle[:, 0] > x0) & (middle[:, 0] < x1) & (middle[:, 1] > y0) & (middle[:, 1] < y1)
        stones.faces[-1] = stones.faces[-1][~(gone[faces].any(axis=1) | within)]


def leaded_window(kit, x, z, facing, size, reveal, stone, pane, proud=0.02):
    """An opening through a wall whose face is at `z`: dressed stones round it, a sill; `reveal` metres in, leaded panes.
    `size`: its width, height and sill."""
    w, h, sill = size
    deep = reveal + 0.03 + proud
    at = z - facing * (deep / 2 - proud)
    low, high = h * 0.36 / 1.05, h * 0.68 / 1.05
    courses = [(0.0, low), (low, high), (high, h)]
    for side in (-1, 1):
        for k, (y0, y1) in enumerate(courses):
            wide = 0.2 if k % 2 else 0.14
            kit.block((x + side * (w / 2 + wide / 2 - 0.012), sill + (y0 + y1) / 2, at), (wide, y1 - y0 - 0.006, deep), stone, bevel=0.012, name="quoin")
    kit.block((x, sill - 0.045, at + facing * 0.03), (w + 0.34, 0.09, deep + 0.05), stone, bevel=0.014, name="sill")
    back = z - facing * reveal
    kit.block((x, sill + h / 2, back), (w, h, 0.01), pane, name="night")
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
