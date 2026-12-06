"""Cutlery lying on a table: an iron knife with a wooden grip, a round wooden spoon, and the kitchen's ladle. Small and
flat: the pivot is the middle of what touches the table."""

FAMILY = "cutlery"
BUDGET = "clutter"
VARIANTS = {
    "knife": {"kind": "knife"},
    "spoon": {"kind": "spoon"},
    "ladle": {"kind": "ladle"},
}


def build(prop, kind):
    if kind == "knife":
        prop.box((-0.055, 0.006, 0), (0.1, 0.012, 0.018), "wood_dark", grain="x", lods=(0, 1, 2), name="grip")
        prop.box((0.006, 0.007, 0), (0.022, 0.014, 0.022), "iron", lods=(0, 1), name="bolster")
        prop.box((0.07, 0.004, 0.001), (0.11, 0.003, 0.02), "iron", lods=(0, 1, 2), name="blade")
        prop.box((0.13, 0.004, -0.002), (0.02, 0.003, 0.014), "iron", rotate=(0, 20, 0), lods=(0,), name="point")
        return
    bowl, length, depth = (0.024, 0.13, 0.008) if kind == "spoon" else (0.045, 0.3, 0.03)
    material = "wood" if kind == "spoon" else "iron"
    dx = bowl - length / 2   # the bowl's middle from the pivot: the whole length centred on it
    for lod, sides in enumerate((14, 8, 6)):
        lods = (lod,)
        # The bowl lies on the table: a shallow cup, its inside facing up.
        prop.lathe([(bowl * 0.5, 0.0), (bowl * 0.9, depth * 0.5), (bowl, depth)], sides, material, caps=(True, False),
                   lods=lods, name="bowl", smooth=lod < 2, centre=(dx, 0, 0))
        if lod < 2:
            prop.lathe([(bowl - 0.002, depth), (bowl * 0.45, depth * 0.25)], sides, material, caps=(False, True), lods=lods,
                       name="inside", smooth=True, centre=(dx, 0, 0))
    # The handle rises from the bowl's rim to the table at its end.
    rise = depth
    handle = length - bowl
    prop.box((dx + bowl + handle / 2 - 0.002, rise / 2 + 0.003, 0), (handle, 0.006, 0.012 if kind == "spoon" else 0.014),
             material, rotate=(0, 0, -(rise / handle) * 57.3 * 0.6), grain="x", lods=(0, 1, 2), name="handle")
