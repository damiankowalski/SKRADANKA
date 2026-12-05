"""A walking staff: a crooked, knotted shaft of dark wood crowned with a small brass lantern, a horn orb glowing inside
a cage of four brass ribs under a pointed cap (the forest witch's, after the owner's photo 3, 2026-12-05).

Held: the pivot is where the hand closes (PIVOT = "grip"), the shaft runs along +Y, its foot 0.86 m below the grip, so
the staff stands on the ground in a hanging hand. Its light is a separate entity the game sets in the orb
(Tools/BuildDemoProject.py STAFF_LIGHT): the orb only glows.
"""

FAMILY = "staff"
BUDGET = "clutter"
PIVOT = "grip"
VARIANTS = {
    "witch": {"below": 0.86, "above": 0.78, "orb": 0.045},
}

# The shaft's pieces: (bottom, top) as fractions of its length, the sideways lean of their axis (x, z metres) and the
# knot swelling where each one meets the next: each piece is turned round its own axis, so the shaft bends at the knots.
PIECES = [(0.0, 0.24, (0.0, 0.0)), (0.22, 0.47, (0.012, -0.006)), (0.45, 0.7, (-0.004, 0.01)),
          (0.68, 0.9, (0.01, 0.004)), (0.88, 1.0, (0.002, 0.0))]


def build(prop, below, above, orb):
    length = below + above
    foot = -below
    top = foot + length                          # the shaft's top, where the lantern's cup sits
    for lods, sides in (((0,), 6), ((1,), 5)):
        for k, (a, b, (x, z)) in enumerate(PIECES):
            y0, y1 = foot + a * length, foot + b * length
            r0, r1 = 0.017 - 0.004 * a, 0.017 - 0.004 * b
            knot = 1.35 if k < len(PIECES) - 1 else 1.0
            prop.lathe([(r0 * 0.9, y0), (r0, y0 + 0.02), (r1, y1 - 0.025), (r1 * knot, y1)],
                       sides, "wood_dark", centre=(x, 0, z), caps=(k == 0, False), lods=lods, name="shaft",
                       phase=0.4 * k)
    prop.lathe([(0.016, foot), (0.013, top)], 4, "wood_dark", caps=(True, False), lods=(2,), name="shaft")

    # The lantern: a brass cup on the shaft's top, the orb in it, four ribs up to a pointed cap and a finial ring.
    cup_top = top + 0.03
    middle = cup_top + orb
    cap_bottom = middle + orb + 0.006
    prop.lathe([(0.014, top - 0.01), (0.02, top + 0.005), (orb * 0.85, cup_top - 0.006), (orb * 0.9, cup_top)], 8,
               "brass", caps=(True, True), lods=(0, 1), name="cup")
    ring = [(orb * s, middle + orb * c) for s, c in ((0.1, -0.99), (0.5, -0.87), (0.87, -0.5), (1.0, 0.0), (0.87, 0.5),
                                                     (0.5, 0.87), (0.1, 0.99))]
    prop.lathe(ring, 8, "horn", caps=(True, True), lods=(0,), name="orb", smooth=True)
    prop.lathe(ring[::2], 5, "horn", caps=(True, True), lods=(1, 2), name="orb", smooth=True)
    for x, z in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        prop.box((x * (orb + 0.004), middle, z * (orb + 0.004)), (0.006, 2 * orb + 0.012, 0.006), "brass", lods=(0,),
                 name="rib")
    prop.lathe([(orb * 1.05, cap_bottom), (orb * 1.1, cap_bottom + 0.008), (0.012, cap_bottom + 0.05),
                (0.004, cap_bottom + 0.075)], 8, "brass", caps=(True, True), lods=(0, 1), name="cap")
    prop.box((0, cap_bottom + 0.088, 0), (0.026, 0.026, 0.005), "brass", rotate=(0, 0, 45), lods=(0,), name="finial")
    prop.lathe([(orb * 0.9, top), (orb * 1.05, cap_bottom + 0.02), (0.004, cap_bottom + 0.07)], 4, "brass",
               caps=(True, False), lods=(2,), name="lantern")
    prop.collide((0, (foot + cap_bottom + 0.075) / 2, 0), (0.05, (cap_bottom + 0.075 - foot) / 2, 0.05))
