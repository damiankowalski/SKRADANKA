"""Tableware for the feast and the kitchen: pewter plates, a big platter and goblets, and a square wooden trencher.
Turned shapes are smooth-shaded lathes; a plate's top is its own surface dipping to a flat well."""

FAMILY = "tableware"
BUDGET = "clutter"
VARIANTS = {
    "plate": {"kind": "plate", "radius": 0.12},
    "platter": {"kind": "plate", "radius": 0.21},
    "goblet": {"kind": "goblet", "radius": 0.04},
    "trencher": {"kind": "trencher", "radius": 0.13},
}

SEGMENTS = (24, 12, 8)
GOBLET_SEGMENTS = (16, 10, 6)


def build(prop, kind, radius):
    r = radius
    if kind == "trencher":
        prop.box((0, 0.009, 0), (2 * r, 0.018, 2 * r * 0.8), "wood", grain="x", name="trencher")
        return
    for lod, sides in enumerate(SEGMENTS if kind == "plate" else GOBLET_SEGMENTS):
        lods = (lod,)
        if kind == "plate":
            rim = 0.02 if r < 0.15 else 0.026
            outer = [(r * 0.6, 0.0), (r * 0.62, 0.004), (r * 0.85, rim * 0.6), (r, rim)]
            # The top: from the rim down the wide lip into the flat well, which is a disc.
            top = [(r, rim), (r * 0.97, rim), (r * 0.7, rim * 0.45), (r * 0.62, rim * 0.4)]
            if lod == 2:
                outer, top = [outer[0], outer[-1]], [top[0], top[-1]]
            prop.lathe(outer, sides, "pewter", caps=(True, False), lods=lods, name="plate", smooth=lod < 2)
            prop.lathe(top, sides, "pewter", caps=(False, True), lods=lods, name="well", smooth=lod < 2)
        else:
            # A goblet: a domed foot, a stem with a knop, an open bowl with its inside.
            bowl = [(r * 0.18, 0.1), (r * 0.8, 0.115), (r * 0.97, 0.14), (r, 0.17)]
            foot = [(r * 0.85, 0.0), (r * 0.85, 0.005), (r * 0.3, 0.02), (r * 0.15, 0.04), (r * 0.28, 0.06),
                    (r * 0.15, 0.075), (r * 0.18, 0.1)]
            prop.lathe(foot if lod < 2 else [foot[0], foot[3], foot[-1]], sides, "pewter", caps=(True, False), lods=lods,
                       name="foot", smooth=lod < 2)
            prop.lathe(bowl, sides, "pewter", lods=lods, name="bowl", smooth=lod < 2)
            if lod < 2:
                prop.lathe([(r, 0.17), (r - 0.003, 0.17)], sides, "pewter", lods=lods, name="lip")
                inside = [(r * 0.3, 0.115), (r * 0.75, 0.125), (r * 0.94, 0.145), (r - 0.003, 0.17)]
                prop.lathe(inside, sides, "pewter", caps=(True, False), inside=True, lods=lods, name="inside", smooth=True)
