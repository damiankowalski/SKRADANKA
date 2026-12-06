"""Bottles of dark glass (opaque: the engine draws no transparency), stoppered with a cork: a wine bottle, a squat
brown one and a tall slender one. Smooth-shaded lathes; the glass is glossy."""

FAMILY = "bottle"
BUDGET = "clutter"
VARIANTS = {
    "wine": {"profile": [(0.034, 0.0), (0.036, 0.01), (0.036, 0.19), (0.03, 0.22), (0.014, 0.25), (0.013, 0.29),
                         (0.015, 0.295)], "glass": "glass_green"},
    "squat": {"profile": [(0.05, 0.0), (0.056, 0.015), (0.058, 0.09), (0.045, 0.13), (0.018, 0.15), (0.016, 0.18),
                          (0.018, 0.185)], "glass": "glass_brown"},
    "tall": {"profile": [(0.028, 0.0), (0.03, 0.01), (0.03, 0.24), (0.022, 0.28), (0.011, 0.31), (0.01, 0.35),
                         (0.012, 0.355)], "glass": "glass_green"},
}

SEGMENTS = (16, 10, 6)


def build(prop, profile, glass):
    top = profile[-1][1]
    cork = profile[-2][0] * 0.95
    for lod, sides in enumerate(SEGMENTS):
        lods = (lod,)
        body = profile if lod < 2 else [profile[0], profile[2], profile[4], profile[-1]]
        prop.lathe(body, sides, glass, caps=(True, False), lods=lods, name="glass", smooth=lod < 2)
        # The cork, standing a little proud of the lip.
        prop.lathe([(cork, top - 0.012), (cork, top + 0.012)], max(6, sides // 2), "wood", caps=(False, True), lods=lods,
                   name="cork")
        if lod < 2:
            prop.lathe([(profile[-1][0], top), (cork, top)], sides, glass, lods=lods, name="lip")
    widest = max(r for r, _ in profile)
    prop.collide((0, (top + 0.012) / 2, 0), (widest, (top + 0.012) / 2, widest))
