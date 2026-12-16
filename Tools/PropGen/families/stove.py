"""A cast-iron stove: a riveted box on four bowed legs, a door on the front (-Z) with embers glowing through its
grate, a hob rail round the top, and a flue pipe up to the ceiling with a damper. The fire's light is the scene's."""

import math

FAMILY = "stove"
BUDGET = "furniture"
VARIANTS = {
    "box": {"width": 0.7, "depth": 0.55, "body": 0.62, "flue": 2.2},
}

LEGS = 0.18


def build(prop, width, depth, body, flue):
    top = LEGS + body
    # The body: a box with a thicker top plate and a plinth band.
    prop.box((0, LEGS + body / 2, 0), (width, body, depth), "cast_iron", lods=(0, 1, 2), name="body")
    prop.box((0, top + 0.02, 0), (width + 0.06, 0.04, depth + 0.06), "cast_iron", lods=(0, 1), name="top")
    prop.box((0, LEGS + 0.03, 0), (width + 0.03, 0.06, depth + 0.03), "cast_iron", lods=(0,), name="plinth")
    # The door: embers behind a grate, a frame, a handle.
    fz = -depth / 2
    prop.box((0, LEGS + body * 0.45, fz - 0.002), (width * 0.55, body * 0.4, 0.004), "ember", lods=(0, 1, 2), name="embers")
    dw, dh = width * 0.62, body * 0.5
    for (cx, cy), (w, h) in (((0, LEGS + body * 0.45 + dh / 2), (dw, 0.035)), ((0, LEGS + body * 0.45 - dh / 2), (dw, 0.035)),
                             ((-dw / 2, LEGS + body * 0.45), (0.035, dh)), ((dw / 2, LEGS + body * 0.45), (0.035, dh))):
        prop.box((cx, cy, fz - 0.012), (w, h, 0.02), "cast_iron", lods=(0, 1), name="door")
    for k in range(6):
        prop.box((-width * 0.25 + width * 0.1 * k, LEGS + body * 0.45, fz - 0.014), (0.014, dh - 0.03, 0.012), "cast_iron",
                 lods=(0,), name="grate")
    prop.box((dw / 2 + 0.03, LEGS + body * 0.45, fz - 0.04), (0.02, 0.1, 0.02), "brass", lods=(0,), name="handle")
    # Rivets along the front's edges.
    for k in range(7):
        rx = -width / 2 + 0.04 + (width - 0.08) * k / 6
        for ry in (LEGS + 0.08, top - 0.05):
            prop.box((rx, ry, fz - 0.004), (0.016, 0.016, 0.008), "cast_iron", lods=(0,), name="rivet")
    # The legs: short, bowed outwards.
    for sx in (-1, 1):
        for sz in (-1, 1):
            prop.box((sx * (width / 2 - 0.05), LEGS / 2 + 0.004, sz * (depth / 2 - 0.05)), (0.05, LEGS - 0.002, 0.05), "cast_iron",
                     rotate=(sz * 8, 0, -sx * 8), lods=(0, 1), name="leg")
    # The hob rail on brackets, a hand's width above the top.
    for sx in (-1, 1):
        prop.box((sx * (width / 2 + 0.06), top + 0.08, 0), (0.02, 0.02, depth + 0.1), "brass", grain="z", lods=(0,),
                 name="rail")
        for sz in (-1, 1):
            prop.box((sx * (width / 2 + 0.035), top + 0.06, sz * depth / 2), (0.05, 0.016, 0.016), "cast_iron", lods=(0,),
                     name="bracket")
    # The flue: a pipe from the top's back up to the ceiling, a collar and a damper handle.
    fx, fzz = 0.0, depth * 0.2
    for lods, sides in (((0,), 14), ((1,), 8), ((2,), 6)):
        prop.lathe([(0.075, top + 0.04), (0.075, top + 0.04 + flue)], sides, "cast_iron", centre=(fx, 0, fzz), lods=lods,
                   name="flue", smooth=lods[0] < 2)
    prop.lathe([(0.1, top + 0.04), (0.09, top + 0.12)], 14, "cast_iron", centre=(fx, 0, fzz), caps=(False, True),
               lods=(0, 1), name="collar")
    prop.box((fx + 0.11, top + 0.5, fzz), (0.08, 0.015, 0.015), "brass", lods=(0,), name="damper")
    for y in (top + 0.9, top + 1.6):
        prop.lathe([(0.082, y - 0.012), (0.082, y + 0.012)], 14, "cast_iron", centre=(fx, 0, fzz), lods=(0,), name="seam")
    prop.collide((0, (top + 0.04) / 2, 0), (width / 2 + 0.02, (top + 0.04) / 2, depth / 2 + 0.02))
    prop.collide((fx, top + 0.04 + flue / 2, fzz), (0.08, flue / 2, 0.08))
