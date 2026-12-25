"""A grating in a vault's crown: a short shaft up to the churchyard, seen from below. A dressed stone frame hangs a hand's
breadth under the vault, iron bars cross it, and the night sky's cold light stands behind them (the light it throws is the
level's own entity, under the bars). The pivot is the middle of the frame's underside; its top is hidden in the vault."""

FAMILY = "grating"
BUDGET = "furniture"
VARIANTS = {"vault": {"width": 0.62, "length": 1.0, "rise": 0.17}}

FRAME = 0.11  # the stones' width round the opening
BAR = 0.022


def build(prop, width, length, rise):
    x, z = width / 2, length / 2
    for side in (-1, 1):
        prop.box((side * (x + FRAME / 2), rise / 2, 0), (FRAME, rise, length + 2 * FRAME), "dressed_grey", name="jamb", aligned=True)
        prop.box((0, rise / 2, side * (z + FRAME / 2)), (width, rise, FRAME), "dressed_grey", name="head", aligned=True)
    prop.box((0, rise - 0.01, 0), (width, 0.02, length), "night_sky", name="sky")
    for n in range(4):
        prop.box((width * ((n + 0.5) / 4 - 0.5), 0.055, 0), (BAR, BAR, length + 0.04), "iron", lods=(0, 1), name="bar")
    for n in range(3):
        prop.box((0, 0.055 + BAR * 0.8, length * ((n + 1) / 4 - 0.5)), (width + 0.04, BAR, BAR), "iron", lods=(0,), name="cross_bar")
    prop.collide((0, rise / 2, 0), (x + FRAME, rise / 2, z + FRAME))
