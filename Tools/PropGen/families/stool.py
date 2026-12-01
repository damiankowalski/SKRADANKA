"""Stools: a round three-legged milking stool with its legs splayed out, a square tavern stool on four upright legs
held by stretchers."""

import math

FAMILY = "stool"
BUDGET = "clutter"
VARIANTS = {
    "milking": {"height": 0.32, "radius": 0.15, "legs": 3, "round": True, "material": "wood", "splay": 10.0},
    "tavern": {"height": 0.62, "radius": 0.17, "legs": 4, "round": False, "material": "wood_dark", "splay": 0.0},
}

SEAT = 0.04
LEG = 0.035


def build(prop, height, radius, legs, round, material, splay):
    if round:
        prop.lathe([(radius, height - SEAT), (radius, height)], 16, material, caps=(True, True), lods=(0, 1), name="seat")
        prop.lathe([(radius, height - SEAT), (radius, height)], 6, material, caps=(True, True), lods=(2,), name="seat")
    else:
        prop.box((0, height - SEAT / 2, 0), (2 * radius, SEAT, 2 * radius), material, grain="x", lods=(0, 1, 2), name="seat")
    leg_height = height - SEAT
    # Where a leg meets the seat: well inside a round seat, near the corners of a square one.
    reach = radius * 0.6 if round else radius - LEG
    tilt = math.radians(splay)
    for n in range(legs):
        angle = 2 * math.pi * n / legs + (math.pi / 4 if legs == 4 else math.pi / 2)
        # The leg's top sits under the seat at `reach`; leaning out, its middle is half its lean further out and its
        # foot a whole lean (the foot further out than the top, as a stool stands steady).
        out = reach + math.tan(tilt) * leg_height / 2
        x, z = out * math.cos(angle), out * math.sin(angle)
        # Tilted, the leg's lower corner would dip below the floor: lift it by that much and shorten it to match.
        lift = LEG / 2 * math.sin(tilt)
        prop.box((x, leg_height / 2 + lift / 2, z), (LEG, (leg_height - lift) / math.cos(tilt), LEG), material,
                 rotate=(0, -math.degrees(angle), splay), grain="y", lods=(0, 1, 2), name="leg")
    if not round:
        # Stretchers between the legs a third of the way up, on two heights so they do not cross.
        span = 2 * reach
        for side, y in ((0, leg_height * 0.3), (1, leg_height * 0.36)):
            for s in (-1, 1):
                if side == 0:
                    prop.box((0, y, s * reach), (span, 0.025, 0.02), material, grain="x", lods=(0, 1), name="stretcher")
                else:
                    prop.box((s * reach, y, 0), (0.02, 0.025, span), material, grain="z", lods=(0, 1), name="stretcher")
    prop.collide((0, height / 2, 0), (radius + math.tan(tilt) * leg_height, height / 2, radius + math.tan(tilt) * leg_height))
