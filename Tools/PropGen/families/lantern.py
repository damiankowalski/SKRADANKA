"""A hand lantern: an iron frame with horn panes lit from inside, a conical cap and a bail ring to carry it by.

Held: the pivot is the bail's top, where the hand closes (PIVOT = "grip"), and the lantern hangs down along -Y from
it. Its light is a separate entity the game hangs inside it (Scripts/AI/Props.lua): the panes only glow.
"""

FAMILY = "lantern"
BUDGET = "clutter"
PIVOT = "grip"
VARIANTS = {
    "hand": {"width": 0.12, "body": 0.17},
    "cold": {"width": 0.12, "body": 0.17, "pane": "horn_cold"},  # the same one, out
}


def build(prop, width, body, pane="horn"):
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
            centre = (sign * (half - 0.006), (top + bottom) / 2, 0) if axis == "x" else (0, (top + bottom) / 2, sign * (half - 0.006))
            size = (0.004, body - 0.012, width - 0.024) if axis == "x" else (width - 0.024, body - 0.012, 0.004)
            prop.box(centre, size, pane, lods=(0,), name="pane")
    prop.box((0, (top + bottom) / 2, 0), (width - 0.006, body - 0.012, width - 0.006), pane, lods=(1, 2), name="panes")
    prop.box((0, bottom - 0.008, 0), (width + 0.012, 0.016, width + 0.012), "iron", lods=(0, 1), name="base")
    prop.box((0, bottom + 0.012, 0), (width - 0.024, 0.008, width - 0.024), "iron", lods=(0,), name="floor")
    # Far away: the cap and the base as boxes around the glowing body.
    prop.box((0, cap_bottom + 0.012, 0), (width + 0.03, 0.05, width + 0.03), "iron", lods=(2,), name="cap")
    prop.box((0, bottom - 0.008, 0), (width + 0.012, 0.016, width + 0.012), "iron", lods=(2,), name="base")
    prop.collide((0, (bottom - 0.016) / 2, 0), (half + 0.006, (-bottom + 0.016) / 2, half + 0.006))
