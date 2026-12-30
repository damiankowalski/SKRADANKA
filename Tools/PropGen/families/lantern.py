"""A hand lantern: an iron frame with horn panes lit from inside, a conical cap and a bail ring to carry it by.

Held: the pivot is the bail's top, where the hand closes (PIVOT = "grip"), and the lantern hangs down along -Y from
it. Its light is a separate entity the game hangs inside it (Scripts/AI/Props.lua): the panes only glow, brightest before
the flame and duller towards the frame (wax_glow.py's picture, its hot end in the pane's middle).
"""

from propgen import shape

FAMILY = "lantern"
BUDGET = "clutter"
KIT = ("shape.py",)
PIVOT = "grip"
VARIANTS = {
    "hand": {"width": 0.12, "body": 0.17},
}


FLAME = 0.42           # the flame's height in the body, of it
HOT, DULL = 0.12, 0.8  # where on the glow's picture a pane's middle and its corners lie


def pane(prop, axis, sign, out, low, high, half, lods):
    """A horn pane, a fan round the flame's place, facing out along `axis`."""
    part = shape.part(prop, "horn_lit", lods, "pane")
    middle = low + (high - low) * FLAME

    def at(u, y):
        return (sign * out, y, u) if axis == "x" else (u, y, sign * out)

    normal = (sign, 0, 0) if axis == "x" else (0, 0, sign)
    ring = [(-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1)]
    rings = ((0.0, 0.5, HOT, 0.42), (0.5, 1.0, 0.42, DULL))
    if 2 in lods:  # far away: a middle and four corners
        ring, rings = ring[1::2], ((0.0, 1.0, HOT, DULL),)
    for near, far, v0, v1 in rings:
        for (a, b), (c, d) in zip(ring, ring[1:] + ring[:1]):
            def point(u, t, share):
                return at(u * half * share, middle + (high - middle if t > 0 else middle - low) * t * share)
            points, places = [point(a, b, far), point(c, d, far)], [v1, v1]
            if near:
                points, places = points + [point(c, d, near), point(a, b, near)], places + [v0, v0]
            else:
                points, places = points + [at(0, middle)], places + [v0]
            shape.face(part, points, normal, [(0.5, v) for v in places])


def build(prop, width, body):
    half = width / 2
    cap_bottom = -0.07
    top = cap_bottom - 0.005           # the body's top
    bottom = top - body
    # The bail: a flat iron ring over the cap, its two arms down to the cap's sides.
    prop.box((0, -0.006, 0), (0.09, 0.012, 0.012), "iron", lods=(0, 1), name="bail")
    for side in (-1, 1):
        prop.box((side * 0.045, -0.035, 0), (0.008, 0.058, 0.008), "iron", lods=(0, 1), name="bail")
    # Cap: a cone with a chimney, square like the frame.
    prop.lathe([(half * 1.45, cap_bottom - 0.012), (half * 1.45, cap_bottom), (0.025, -0.035), (0.018, -0.03)], 4, "iron",
               caps=(True, True), lods=(0, 1), name="cap", phase=0.7853981633974483)
    # Four corner posts, horn panes between them, a base plate.
    for x in (-1, 1):
        for z in (-1, 1):
            prop.box((x * (half - 0.006), (top + bottom) / 2, z * (half - 0.006)), (0.012, body, 0.012), "iron", lods=(0,),
                     name="post")
    for axis in ("x", "z"):
        for sign in (-1, 1):
            pane(prop, axis, sign, half - 0.006, bottom + 0.006, top - 0.006, half - 0.012, (0,))
            pane(prop, axis, sign, half - 0.003, bottom + 0.006, top - 0.006, half - 0.003, (1,))
            pane(prop, axis, sign, half - 0.003, bottom + 0.006, top - 0.006, half - 0.003, (2,))
            for along, length, y in (((0, 1), body, (top + bottom) / 2), ((1, 0), width - 0.02, bottom + body * 0.62)):  # the bars that hold it
                thick = (length if along[0] else 0.005, length if along[1] else 0.005)
                centre = (sign * (half - 0.004), y, 0) if axis == "x" else (0, y, sign * (half - 0.004))
                prop.box(centre, (0.006, thick[1], thick[0]) if axis == "x" else (thick[0], thick[1], 0.006), "iron", lods=(0,), name="bar")
    prop.box((0, bottom - 0.008, 0), (width + 0.012, 0.016, width + 0.012), "iron", lods=(0, 1), name="base")
    prop.box((0, bottom + 0.012, 0), (width - 0.024, 0.008, width - 0.024), "iron", lods=(0,), name="floor")
    # Far away: the cap and the base as boxes around the glowing body.
    prop.box((0, cap_bottom + 0.012, 0), (width + 0.03, 0.05, width + 0.03), "iron", lods=(2,), name="cap")
    prop.box((0, bottom - 0.008, 0), (width + 0.012, 0.016, width + 0.012), "iron", lods=(2,), name="base")
    prop.collide((0, (bottom - 0.016) / 2, 0), (half + 0.006, (-bottom + 0.016) / 2, half + 0.006))
