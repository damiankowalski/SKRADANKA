"""Willow baskets, built in Blender (ENGINE = "blender"): the woven body as rows of rods bulging between upright stakes,
a thick rolled rim and bent handles, all round rods shaded smooth (Blender's vertex normals along swept tubes). A
round basket with a handle over it, a tall laundry basket with two side grips, and a flat bread basket. Open at the
top, with an inside and a floor."""

import math

FAMILY = "basket"
BUDGET = "furniture"
ENGINE = "blender"
VARIANTS = {
    "round": {"radius": 0.17, "foot": 0.13, "height": 0.2, "rows": 7, "handle": "over"},
    "laundry": {"radius": 0.24, "foot": 0.2, "height": 0.45, "rows": 11, "handle": "grips"},
    "bread": {"radius": 0.2, "foot": 0.17, "height": 0.08, "rows": 3, "handle": None},
}

WALL = 0.012
SEGMENTS = (16, 10, 6)


def build(kit, radius, foot, height, rows, handle):
    def radius_at(y):
        return foot + (radius - foot) * y / height

    for lod, sides in enumerate(SEGMENTS):
        lods = (lod,)
        if lod == 2:
            kit.lathe([(foot, 0.0), (radius, height)], sides, "wicker", lods=lods, name="body", smooth=False)
            kit.disc(foot, 0.0, sides, "wicker", up=False, lods=lods, name="foot")
            continue
        # The weave: each row of rods bulges out a little between its top and bottom.
        profile = []
        for n in range(rows):
            y0, y1 = height * n / rows, height * (n + 1) / rows
            profile += [(radius_at(y0), y0), (radius_at((y0 + y1) / 2) + 0.01, (y0 + y1) / 2)]
        profile.append((radius_at(height), height))
        kit.lathe(profile if lod == 0 else profile[::2] + ([profile[-1]] if len(profile) % 2 == 0 else []), sides,
                  "wicker", lods=lods, name="weave")
        kit.lathe([(foot - WALL, 0.01), (radius - WALL, height)], sides, "wicker", lods=lods, name="inside", inside=True)
        kit.disc(foot - WALL, 0.01, sides, "wicker", up=True, lods=lods, name="floor")
        kit.disc(foot, 0.0, sides, "wicker", up=False, lods=lods, name="foot")
        # The rolled rim: a ring of rod over the top edge.
        ring = [((radius - WALL / 2) * math.cos(a), height, (radius - WALL / 2) * math.sin(a))
                for a in (2 * math.pi * k / sides for k in range(sides))]
        kit.tube(ring, 0.012, 6 if lod == 0 else 4, "wicker", lods=lods, name="rim", closed=True)
        if handle == "over":
            # Bent over the basket from side to side.
            arc = [((radius - WALL / 2) * math.cos(math.pi * k / 8), height + 0.2 * math.sin(math.pi * k / 8), 0.0)
                   for k in range(9)]
            kit.tube(arc, 0.011, 6 if lod == 0 else 4, "wicker", lods=lods, name="handle")
        elif handle == "grips":
            for sign in (-1, 1):
                grip = [(sign * (radius + 0.035 * math.sin(math.pi * k / 4)), height - 0.03,
                         0.08 * math.cos(math.pi * k / 4)) for k in range(5)]
                kit.tube(grip, 0.01, 6 if lod == 0 else 4, "wicker", lods=lods, name="grip")
    top = height + (0.2 if handle == "over" else 0.0)
    kit.collide((0, top / 2, 0), (radius + (0.045 if handle == "grips" else 0.0), top / 2, radius))
