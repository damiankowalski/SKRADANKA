"""What burns on walls. A wall torch in its iron sconce: a back plate nailed to the wall (on -Z), an arm out to a cup of iron straps, and a
torch standing in it, leaning out a little, its head wrapped in pitch-soaked rags. The flame and its light are the
scene's (FlameComponent and a flickering lamp, Tools/BuildDemoProject.py); the prop is iron, wood and pitch. Placed
with its back plate against a wall: the pivot is the middle of its footprint, 0.13 m out from the wall's face. `candles`:
the manor's, two candles on brass arms before a polished plate, 0.1 m out."""

import math

from propgen import shape

FAMILY = "sconce"
BUDGET = "clutter"
KIT = ("shape.py",)
VARIANTS = {
    "torch": {"torch": True},
    "empty": {"torch": False},
    "candles": {"torch": False, "arms": (-0.09, 0.09)},
}

WALL = -0.13      # the back plate's back, from the pivot
HEIGHT = 0.78     # the torch's top above the plate's foot
CUP_Y = 0.22
CUP_Z = 0.1
CANDLE_TOP, CANDLE_Z = 0.27, -0.03  # `candles`: a wick's height and its place before the pivot


def candles(prop, arms):
    """The candles' tops, where the scene lights them, are at (arm, CANDLE_TOP, CANDLE_Z)."""
    back = 0.1
    prop.prism([(-0.05, 0.0), (0.05, 0.0), (0.085, 0.09), (0.085, 0.25), (0.0, 0.36), (-0.085, 0.25), (-0.085, 0.09)], 0.012, "brass", z=back - 0.006, lods=(0, 1), name="plate")
    prop.lathe([(0.03, -0.01), (0.022, 0.01)], 10, "brass", centre=(0, 0.1, back - 0.02), rotate=(90, 0, 0), lods=(0,), name="boss", caps=(True, True))
    for x in arms:
        for lod, sides in ((0, 10), (1, 5)):
            shape.rod(prop, [(0, 0.1, back - 0.012), (x * 0.5, 0.055, 0.04), (x, 0.06, CANDLE_Z), (x, 0.1, CANDLE_Z)], [0.008, 0.007, 0.007, 0.008], sides // 2 + lod, "brass", (lod,), "arm")
            prop.lathe([(0.012, 0.1), (0.036, 0.112), (0.038, 0.12)], sides, "brass", centre=(x, 0, CANDLE_Z), lods=(lod,), name="pan", caps=(lod == 0, True))
            prop.lathe([(0.012, 0.12), (0.011, CANDLE_TOP)], sides - 2, "wax", centre=(x, 0, CANDLE_Z), lods=(lod,), name="candle", caps=(False, True))
    prop.box((0, 0.18, back - 0.006), (0.15, 0.34, 0.012), "brass", lods=(2,), name="plate")
    prop.box((0, 0.15, 0.0), (0.2, 0.18, 0.04), "wax", lods=(2,), name="candles")
    prop.collide((0, 0.18, 0.03), (0.12, 0.18, 0.07))


def build(prop, torch, arms=()):
    if arms:
        candles(prop, arms)
        return
    # The back plate and its two nails.
    prop.box((0, 0.14, WALL + 0.006), (0.07, 0.28, 0.012), "iron", lods=(0, 1, 2), name="plate")
    for y in (0.04, 0.24):
        prop.box((0, y, WALL + 0.014), (0.014, 0.014, 0.006), "iron", lods=(0,), name="nail")
    # The arm: from the plate out and up to the cup, with a brace below it.
    dz, dy = CUP_Z - WALL, CUP_Y - 0.15
    arm = math.hypot(dz, dy)
    prop.box((0, (0.15 + CUP_Y) / 2, (WALL + CUP_Z) / 2), (0.016, 0.016, arm), "iron",
             rotate=(-math.degrees(math.atan2(dy, dz)), 0, 0), lods=(0, 1), name="arm")
    dz2, dy2 = CUP_Z - 0.02 - WALL, CUP_Y - 0.02
    brace = math.hypot(dz2, dy2)
    prop.box((0, 0.01 + dy2 / 2 + 0.005, WALL + dz2 / 2), (0.012, 0.012, brace), "iron",
             rotate=(-math.degrees(math.atan2(dy2, dz2)), 0, 0), lods=(0,), name="brace")
    # The cup: a ring of four upright straps on a collar.
    prop.lathe([(0.04, CUP_Y - 0.01), (0.04, CUP_Y + 0.01)], 8, "iron", centre=(0, 0, CUP_Z), lods=(0, 1), name="collar")
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        prop.box((0.045 * math.cos(a), CUP_Y + 0.05, CUP_Z + 0.045 * math.sin(a)), (0.008, 0.1, 0.014), "iron",
                 rotate=(0, -math.degrees(a), 0), lods=(0,), name="strap")
    prop.lathe([(0.045, CUP_Y + 0.09), (0.05, CUP_Y + 0.1)], 8, "iron", centre=(0, 0, CUP_Z), lods=(0,), name="rim")
    if torch:
        # The torch: a shaft from below the cup up past it, the head wrapped thick in rags.
        tilt = 8.0
        base = CUP_Y - 0.08
        shaft = HEIGHT - 0.09 - base
        lean = math.sin(math.radians(tilt))
        mid_y = base + shaft / 2
        prop.lathe([(0.022, -shaft / 2), (0.028, shaft / 2)], 8, "wood", centre=(0, mid_y, CUP_Z + lean * shaft / 2),
                   rotate=(tilt, 0, 0), lods=(0, 1), name="shaft")
        head_y = base + shaft
        head_z = CUP_Z + lean * shaft
        prop.lathe([(0.032, -0.01), (0.05, 0.04), (0.046, 0.11), (0.026, 0.13)], 8, "pitch",
                   centre=(0, head_y, head_z + 0.01), rotate=(tilt, 0, 0), caps=(True, True), lods=(0, 1), name="head")
        prop.box((0, (base + HEIGHT) / 2, CUP_Z + 0.02), (0.06, HEIGHT - base, 0.06), "pitch", lods=(2,), name="torch")
    prop.collide((0, 0.2, (WALL + CUP_Z + 0.05) / 2), (0.06, 0.2, (CUP_Z + 0.05 - WALL) / 2))
