"""Yard and vineyard tools standing on their working end: a twig broom, a spade, a pitchfork and a hoe, on ash
handles. The game leans them against walls by turning them; the pivot is the middle of the end that touches the
ground."""

FAMILY = "tool"
BUDGET = "clutter"
VARIANTS = {
    "broom": {"kind": "broom", "handle": 1.3},
    "spade": {"kind": "spade", "handle": 1.1},
    "pitchfork": {"kind": "pitchfork", "handle": 1.4},
    "hoe": {"kind": "hoe", "handle": 1.35},
}


def shaft(prop, bottom, top, radius=0.016):
    for lods, sides in (((0, 1), 8), ((2,), 4)):
        prop.lathe([(radius, bottom), (radius * 0.9, top)], sides, "wood", caps=(False, True), lods=lods, name="handle",
                   smooth=lods != (2,))


def build(prop, kind, handle):
    if kind == "broom":
        head = 0.38
        for lods, sides in (((0, 1), 12), ((2,), 6)):
            prop.lathe([(0.11, 0.0), (0.09, 0.12), (0.05, 0.3), (0.025, head)], sides, "straw", caps=(True, True), lods=lods,
                       name="twigs")
        prop.lathe([(0.052, 0.27), (0.048, 0.31)], 12, "wood_dark", lods=(0,), name="binding")
        shaft(prop, head - 0.05, head + handle)
        return
    if kind == "spade":
        prop.box((0, 0.14, 0), (0.19, 0.28, 0.006), "iron", grain="y", lods=(0, 1, 2), name="blade")
        prop.lathe([(0.024, 0.26), (0.02, 0.36)], 8, "iron", caps=(False, True), lods=(0, 1), name="socket")
        shaft(prop, 0.3, 0.3 + handle)
        prop.box((0, 0.3 + handle + 0.02, 0), (0.14, 0.03, 0.03), "wood", grain="x", lods=(0, 1), name="grip")
        return
    if kind == "pitchfork":
        tines = 0.3
        for x in (-0.06, 0.0, 0.06):
            prop.box((x, tines / 2, 0), (0.008, tines, 0.008), "iron", grain="y", lods=(0, 1), name="tine")
        prop.box((0, tines + 0.01, 0), (0.14, 0.02, 0.012), "iron", grain="x", lods=(0, 1, 2), name="bridge")
        prop.box((0, tines / 2, 0), (0.12, tines, 0.006), "iron", lods=(2,), name="tines")
        prop.lathe([(0.02, tines + 0.02), (0.017, tines + 0.1)], 8, "iron", caps=(False, True), lods=(0, 1), name="socket")
        shaft(prop, tines + 0.05, tines + 0.05 + handle)
        return
    # The hoe: a blade square to the handle, its edge on the ground.
    prop.box((0, 0.048, 0.0), (0.16, 0.1, 0.006), "iron", rotate=(-20, 0, 0), grain="x", lods=(0, 1, 2), name="blade")
    prop.box((0, 0.12, 0.0), (0.03, 0.06, 0.03), "iron", lods=(0, 1), name="eye")
    shaft(prop, 0.1, 0.1 + handle)
