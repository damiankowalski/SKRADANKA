"""Pottery: jugs, mugs, bowls and a storage jar, thrown on a wheel: round (smooth-shaded lathes), open at the top with
a wall of real thickness, unglazed clay outside and a dark glaze over the rim and inside."""

import math

FAMILY = "pottery"
BUDGET = "clutter"
# Profiles: (radius, height) from the foot up, metres; the last ring is the rim. `depth`: how far down the inside is
# modelled (None: to the floor, for open vessels; a narrow neck shows only its first few centimetres).
VARIANTS = {
    "jug": {"profile": [(0.045, 0.0), (0.07, 0.04), (0.08, 0.1), (0.074, 0.15), (0.055, 0.2), (0.04, 0.235),
                        (0.045, 0.27)],
            "segments": 18, "handle": True, "depth": 0.05},
    "mug": {"profile": [(0.04, 0.0), (0.042, 0.05), (0.045, 0.1), (0.047, 0.11)], "segments": 20, "handle": True,
            "depth": None},
    "bowl": {"profile": [(0.05, 0.0), (0.085, 0.02), (0.115, 0.045), (0.13, 0.07), (0.135, 0.075)], "segments": 24,
             "handle": False, "depth": None},
    "storage_jar": {"profile": [(0.12, 0.0), (0.18, 0.07), (0.215, 0.18), (0.215, 0.3), (0.19, 0.42), (0.14, 0.52),
                                (0.11, 0.565), (0.125, 0.6)],
                    "segments": 20, "handle": False, "depth": 0.08},
}

WALL = 0.006   # the pot's wall
FLOOR = 0.01   # the inside's floor above the foot


def radius_at(profile, height):
    """The outer radius at a height (linear between the profile's rings)."""
    for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
        if h0 <= height <= h1:
            return r0 + (r1 - r0) * (height - h0) / ((h1 - h0) or 1.0)
    return profile[-1][0]


def inner_profile(profile, depth):
    """The inside: the outer profile pulled in by the wall, from the floor (or `depth` below the rim) up to the rim."""
    rim = profile[-1][1]
    start = FLOOR if depth is None else rim - depth
    heights = [start] + [h for _, h in profile if start < h < rim] + [rim]
    return [(max(radius_at(profile, h) - WALL, 0.005), h) for h in heights]


def build(prop, profile, segments, handle, depth):
    rim_height = profile[-1][1]
    inside = inner_profile(profile, depth)
    for lods, sides in (((0,), segments), ((1,), max(8, segments // 2))):
        prop.lathe(profile[:-1], sides, "clay", caps=(True, False), lods=lods, name="body", smooth=True)
        prop.lathe(profile[-2:], sides, "glaze", lods=lods, name="rim", smooth=True)
        # The rim's top (a ring running inwards faces up), then the glazed inside with its floor.
        prop.lathe([(profile[-1][0], rim_height), (inside[-1][0], rim_height)], sides, "glaze", lods=lods, name="lip")
        prop.lathe(inside, sides, "glaze", caps=(True, False), inside=True, lods=lods, name="inside", smooth=True)
    widest = max(profile, key=lambda p: p[0])
    coarse = [profile[0]] + ([widest] if widest not in (profile[0], profile[-1]) else []) + [profile[-1]]
    prop.lathe(coarse, 6, "clay", caps=(True, True), lods=(2,), name="body")
    if handle:
        # A strap handle on +X: an arc of short bars from under the rim out and down to the belly.
        top, bottom = rim_height * 0.85, rim_height * 0.3
        reach = widest[0] + 0.03
        start = (radius_at(profile, top) - 0.003, top)
        end = (radius_at(profile, bottom) - 0.003, bottom)
        points = []
        for n in range(9):
            t = n / 8
            # Out from the wall, round the bend and back in: a half ellipse between the two roots.
            a = math.pi * t
            x = start[0] + (end[0] - start[0]) * t + (reach - (start[0] + end[0]) / 2) * math.sin(a)
            y = start[1] + (end[1] - start[1]) * (1 - math.cos(a)) / 2
            points.append((x, y))
        # LOD0 the whole arc, LOD1 the same arc in two bars.
        for lods, arc in (((0,), points), ((1,), points[::4])):
            for (x0, y0), (x1, y1) in zip(arc, arc[1:]):
                length = math.hypot(x1 - x0, y1 - y0)
                angle = math.degrees(math.atan2(y1 - y0, x1 - x0))
                prop.box(((x0 + x1) / 2, (y0 + y1) / 2, 0), (length + 0.006, 0.011, 0.022), "clay",
                         rotate=(0, 0, angle), lods=lods, name="handle")
    prop.collide((0, rim_height / 2, 0), (widest[0], rim_height / 2, widest[0]))
