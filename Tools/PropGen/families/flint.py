"""The thief's flint and steel: a brass striker for one hand, a flint in its jaw against a steel wheel, a wick before it.

Held (PIVOT = "grip"): the pivot is where the hand closes round the brass case, the wick at the top (+Y). The flame and
its light are the game's (Scripts/Flint.lua), at WICK over the pivot.
"""

import math

FAMILY = "flint"
BUDGET = "clutter"
PIVOT = "grip"
VARIANTS = {
    "striker": {"case": 0.085},
}
WICK = 0.085  # metres over the pivot (Scripts/Flint.lua, `wick`)


def build(prop, case):
    top = case / 2
    # The case: a flat brass flask, leather round it where the fingers lie, a cap at the bottom.
    for sides, lods in ((8, (0,)), (6, (1,)), (4, (2,))):
        prop.lathe([(0.011, -top - 0.006), (0.015, -top), (0.015, top - 0.008), (0.009, top)], sides, "brass", caps=(True, True),
                   lods=lods, name="case", smooth=True)
    prop.lathe([(0.0165, -top + 0.012), (0.0165, top - 0.02)], 8, "leather", caps=(True, True), lods=(0,), name="wrap", smooth=True)
    # The wheel stands on edge between two cheeks, the flint held down on it by a sprung jaw.
    prop.box((0, top + 0.012, 0.004), (0.005, 0.02, 0.02), "steel", lods=(0, 1), name="wheel")
    prop.box((0, top + 0.012, 0.004), (0.005, 0.02, 0.02), "steel", rotate=(45, 0, 0), lods=(0, 1), name="wheel")
    for side in (-1, 1):
        prop.box((side * 0.006, top + 0.007, 0.004), (0.003, 0.022, 0.012), "brass", lods=(0,), name="cheek")
    prop.box((0, top + 0.022, 0.017), (0.007, 0.005, 0.03), "steel", rotate=(-28, 0, 0), lods=(0, 1), name="jaw")
    prop.box((0, top + 0.024, 0.006), (0.006, 0.007, 0.009), "stone_dark", rotate=(-28, 0, 0), lods=(0,), name="flint")
    # The wick's tube, in front of the wheel.
    tube = WICK - 0.006
    prop.lathe([(0.004, top - 0.004), (0.004, tube)], 6, "brass", caps=(False, True), lods=(0, 1), name="tube", centre=(0, 0, -0.011))
    prop.lathe([(0.002, tube), (0.0025, WICK)], 5, "cord", caps=(False, True), lods=(0,), name="wick", centre=(0, 0, -0.011))
    prop.collide((0, (WICK - top - 0.006) / 2, 0), (0.017, (WICK + top + 0.006) / 2, 0.024))
