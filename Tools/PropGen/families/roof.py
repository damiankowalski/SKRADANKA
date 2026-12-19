"""Roof pieces for pitched roofs (docs/art/World.md: wooden shingles over dark rafters): a slope of shingles on its
rafters, the ridge's cap, and a gable end of plaster in a timber frame. Pitch 40 degrees. A slope runs up towards +Z,
4 m along it (half the gable's span and a little overhang); two back to back (turned to face each other's way) meet
under the ridge. The gable spans 6 m, the house's depth in the blockout, along X. The prop lab puts a roof together
from them (Tools/BuildDemoProject.py, add_architecture_court)."""

import math

FAMILY = "roof"
BUDGET = "furniture"
VARIANTS = {
    "slope": {"kind": "slope", "width": 4.0, "run": 4.0},
    "ridge": {"kind": "ridge", "width": 4.0, "run": 0.0},
    "gable": {"kind": "gable", "width": 6.0, "run": 0.0},
    # Steep (55 degrees) for a narrow house turning its gable to the street: a 4 m front, slopes 6 m deep from it.
    "gable_steep": {"kind": "gable", "width": 4.0, "run": 0.0, "pitch": 55.0, "infill": "plaster_old"},
    "slope_steep": {"kind": "slope", "width": 6.0, "run": 3.7, "pitch": 55.0},
    "ridge_steep": {"kind": "ridge", "width": 6.0, "run": 0.0, "pitch": 55.0},
}

PITCH = 40.0
DECK = 0.05          # the shingles' thickness
RAFTER = (0.08, 0.14)  # width, depth
RAFTER_SPACING = 0.8
THICK = 0.3          # a gable's wall
TIMBER = 0.16


def build(prop, kind, width, run, pitch=PITCH, infill="plaster"):
    p = math.radians(pitch)
    up = (0.0, math.sin(p), math.cos(p))      # along the slope, towards the ridge
    out = (0.0, math.cos(p), -math.sin(p))    # the slope's normal, out of the roof

    def on_slope(s, n, shift):
        return (0.0, up[1] * s + out[1] * n + shift[1], up[2] * s + out[2] * n + shift[2])

    if kind == "slope":
        depth = RAFTER[1] + DECK
        shift = (0.0, 0.0, -(run * math.cos(p) - depth * math.sin(p)) / 2)
        prop.box(on_slope(run / 2, RAFTER[1] + DECK / 2, shift), (width, DECK, run), "shingles", rotate=(-pitch, 0, 0),
                 grain="z", name="shingles")
        count = int(width / RAFTER_SPACING) + 1
        for n in range(count):
            x = -width / 2 + RAFTER[0] / 2 + (width - RAFTER[0]) * n / (count - 1)
            centre = on_slope(run / 2, RAFTER[1] / 2, shift)
            prop.box((x, centre[1], centre[2]), (RAFTER[0], RAFTER[1], run), "wood_dark", rotate=(-pitch, 0, 0), grain="z",
                     lods=(0, 1) if n in (0, count - 1) else (0,), name="rafter")
        # The bargeboards' collision follows the slope in three steps.
        for n in range(3):
            s0, s1 = run * n / 3, run * (n + 1) / 3
            a, b = on_slope(s0, 0, shift), on_slope(s1, depth, shift)
            prop.collide((0, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2), (width / 2, abs(b[1] - a[1]) / 2, abs(b[2] - a[2]) / 2))
        return
    if kind == "ridge":
        beam = (0.2, 0.25)
        prop.box((0, beam[1] / 2, 0), (width, beam[1], beam[0]), "wood_dark", grain="x", name="ridge_beam")
        cap = 0.4
        for sign in (-1, 1):
            # Two shingled boards over the beam, meeting at its top.
            centre = (0, beam[1] + DECK / 2 + math.sin(p) * cap / 2 - 0.02, sign * math.cos(p) * cap / 2)
            prop.box(centre, (width, DECK, cap), "shingles", rotate=(sign * pitch, 0, 0), grain="z", lods=(0, 1), name="cap")
        return
    # The gable: a plaster triangle, its tie beam, bargeboards on its edges and a king post, standing proud.
    half = width / 2
    height = half * math.tan(p)
    prop.prism([(-half, 0.0), (half, 0.0), (0.0, height)], THICK, infill, name="gable")
    prop.box((0, TIMBER / 2, 0), (width, TIMBER, THICK + 0.04), "wood_dark", grain="x", lods=(0, 1), name="tie_beam")
    edge = math.hypot(half, height)
    for sign in (-1, 1):
        # On the edge, outside the plaster: the roof's slope lies on them.
        centre = (sign * (half / 2 + math.sin(p) * TIMBER / 2), height / 2 + math.cos(p) * TIMBER / 2, 0)
        prop.box(centre, (edge, TIMBER, THICK + 0.04), "wood_dark", rotate=(0, 0, -sign * pitch), grain="x", lods=(0, 1),
                 name="bargeboard")
    prop.box((0, height / 2, 0), (TIMBER, height - TIMBER, THICK + 0.04), "wood_dark", grain="y", lods=(0,), name="king_post")
    for n in range(4):
        y0, y1 = height * n / 4, height * (n + 1) / 4
        w = half * (1 - y0 / height)
        prop.collide((0, (y0 + y1) / 2, 0), (w, (y1 - y0) / 2, THICK / 2))
