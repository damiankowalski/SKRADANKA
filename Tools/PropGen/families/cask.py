"""Casks lying on their cradles: oak staves bulging round the middle, iron hoops, a head at each end and a brass tap
in the front head (-Z), the spout over a drip tray. The great cask stands behind the tavern's bar, taller than the
barmaid; the bar cask sits on the counter."""

FAMILY = "cask"
BUDGET = "furniture"
VARIANTS = {
    "great": {"length": 1.8, "radius": 0.66, "bulge": 0.08, "staves": 26, "hoops": 4, "cradle": 0.42},
    "bar": {"length": 0.62, "radius": 0.2, "bulge": 0.03, "staves": 16, "hoops": 2, "cradle": 0.1},
}

RINGS = 6
CHIME = 0.03


def radius_at(t, radius, bulge):
    return radius + bulge * (1 - (2 * t - 1) ** 2)


def build(prop, length, radius, bulge, staves, hoops, cradle):
    widest = radius + bulge
    cy = cradle + radius * 0.75               # the axis: the cask sits down into its saddles
    centre = (0, cy, 0)
    turn = (-90, 0, 0)                        # the lathe's height runs along -Z: its top is the front head
    half = length / 2
    profile = [(radius_at(i / RINGS, radius, bulge), -half + length * i / RINGS) for i in range(RINGS + 1)]
    prop.lathe(profile, staves, "wood", centre=centre, rotate=turn, board=True, lods=(0,), name="staves")
    coarse = [profile[0], profile[RINGS // 2], profile[-1]]
    prop.lathe(coarse, max(8, staves * 2 // 3), "wood", centre=centre, rotate=turn, board=True, lods=(1,), name="staves")
    prop.lathe(coarse, 8, "wood", centre=centre, rotate=turn, caps=(True, True), lods=(2,), name="staves")
    for end in (-1, 1):
        h = end * (half - CHIME)
        r = radius_at((h + half) / length, radius, bulge) - 0.012
        lip = [(r, h - 0.012), (r, h)] if end > 0 else [(r, h), (r, h + 0.012)]
        prop.lathe(lip, staves, "wood_dark", centre=centre, rotate=turn, caps=(end < 0, end > 0), lods=(0, 1),
                   name="head")
    places = {2: (0.12, 0.88), 4: (0.07, 0.27, 0.73, 0.93)}[hoops]
    for t in places:
        band = 0.05 if length > 1 else 0.03
        r0 = radius_at(max(0.0, t - band / length / 2), radius, bulge) + 0.005
        r1 = radius_at(min(1.0, t + band / length / 2), radius, bulge) + 0.005
        h = -half + t * length
        prop.lathe([(r0, h - band / 2), (r1, h + band / 2)], staves, "iron", centre=centre, rotate=turn, lods=(0, 1),
                   name="hoop")
    # The tap: a brass barrel out of the front head low down, a spout turning down, a key on top.
    scale = radius / 0.55
    front = -half + CHIME
    tap_y = cy - radius * 0.55
    tap_len = 0.12 * scale
    prop.lathe([(0.03 * scale, 0.0), (0.024 * scale, tap_len)], 10, "brass", centre=(0, tap_y, front), rotate=turn,
               caps=(False, True), lods=(0, 1), name="tap")
    spout_z = front - tap_len + 0.015 * scale
    prop.lathe([(0.016 * scale, -0.07 * scale), (0.018 * scale, 0.0)], 8, "brass", centre=(0, tap_y, spout_z),
               caps=(True, False), lods=(0,), name="spout")
    prop.box((0, tap_y + 0.045 * scale, spout_z + 0.03 * scale), (0.07 * scale, 0.014 * scale, 0.014 * scale), "brass",
             lods=(0,), name="key")
    prop.box((0, tap_y + 0.02 * scale, spout_z + 0.03 * scale), (0.012 * scale, 0.05 * scale, 0.012 * scale), "brass",
             lods=(0,), name="key")
    # The cradle: two saddles of heavy timber under the cask, joined by rails.
    saddle_z = half * 0.62
    top = cy - radius * 0.62
    for z in (-saddle_z, saddle_z):
        prop.box((0, top / 2, z), (widest * 1.7, top, 0.1 * max(scale, 0.6)), "wood_dark", grain="x", lods=(0, 1),
                 name="saddle")
        prop.box((0, 0.025, z), (widest * 1.9, 0.05, 0.14 * max(scale, 0.6)), "wood_dark", grain="x", lods=(0,),
                 name="foot")
    for x in (-1, 1):
        prop.box((x * widest * 0.7, 0.06, 0), (0.06 * max(scale, 0.6), 0.06 * max(scale, 0.6), saddle_z * 2 + 0.1),
                 "wood_dark", grain="z", lods=(0,), name="rail")
    prop.box((0, top / 2, 0), (widest * 1.7, top, saddle_z * 2 + 0.1), "wood_dark", lods=(2,), name="cradle")
    prop.collide((0, (cy + widest) / 2, 0), (widest, (cy + widest) / 2, half))
