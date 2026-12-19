"""Weeds and spilt straw at the foot of a town's walls, between the cobbles and the stones (the street's concept art,
Textures/Pictures/concept_street.png): a tuft of grass gone to seed, a dry one, and a scatter of straw from a cart.
Blades are thin boxes leaning out from the middle, placed by a fixed seed. Nobody trips on them: each collides only as
a thin plate on the ground."""

import math
import random

FAMILY = "weeds"
BUDGET = "clutter"
VARIANTS = {
    "tuft": {"kind": "tuft", "blades": 14, "height": 0.32, "material": "grass", "seed": 1},
    "tuft_dry": {"kind": "tuft", "blades": 12, "height": 0.4, "material": "straw", "seed": 2},
    "straw": {"kind": "straw", "blades": 22, "height": 0.6, "material": "straw", "seed": 3},
}


def build(prop, kind, blades, height, material, seed):
    rng = random.Random(seed)
    if kind == "tuft":
        for n in range(blades):
            angle = 2 * math.pi * n / blades + rng.uniform(-0.3, 0.3)
            lean = rng.uniform(15.0, 40.0)                   # degrees from upright
            tall = height * rng.uniform(0.55, 1.0)
            # Tilt the blade about the horizontal axis across its lean, then turn it round the tuft.
            r = math.sin(math.radians(lean)) * tall / 2
            centre = (math.cos(angle) * r, math.cos(math.radians(lean)) * tall / 2 + 0.004, math.sin(angle) * r)
            lods = (0, 1, 2) if n % 4 == 0 else ((0, 1) if n % 2 == 0 else (0,))
            prop.box(centre, (0.012, tall, 0.004), material, rotate=(0, -math.degrees(angle), -lean), lods=lods,
                     name="blade")
        prop.collide((0, 0.005, 0), (0.08, 0.005, 0.08))
        return
    # Straw: stalks lying on the ground every which way, a few on top of the others.
    reach = height / 2
    for n in range(blades):
        x, z = rng.uniform(-reach, reach) * 0.8, rng.uniform(-reach, reach) * 0.8
        length = rng.uniform(0.15, 0.3)
        yaw = rng.uniform(0, 180)
        y = 0.003 + 0.006 * (n % 3)
        lods = (0, 1, 2) if n % 5 == 0 else ((0, 1) if n % 2 == 0 else (0,))
        prop.box((x, y, z), (length, 0.006, 0.008), material, rotate=(0, yaw, 0), lods=lods, name="stalk")
    prop.collide((0, 0.005, 0), (reach * 0.8, 0.005, reach * 0.8))
