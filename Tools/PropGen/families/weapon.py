"""What the hands hold: the thief's hand crossbow and blackjack, the watch's arming sword, drawn or in its scabbard.

Held props have their pivot at the grip, where the hand closes (PIVOT = "grip"): the grip runs along +Y, a blade or
the blackjack's head goes on up from it, a crossbow's stock runs forward along -Z from the top of its pistol grip. The
game hangs them on a bone through a socket (Scripts/AI/Props.lua), which turns the grip into the hand.
"""

import math

FAMILY = "weapon"
BUDGET = "clutter"
PIVOT = "grip"
VARIANTS = {
    "crossbow": {"kind": "crossbow", "length": 0.42, "span": 0.46},
    "blackjack": {"kind": "blackjack", "length": 0.26},
    "sword": {"kind": "sword", "length": 0.78},
    "sword_sheathed": {"kind": "sheathed", "length": 0.78},
}


def hilt(prop, lods):
    """A sword's hilt around the pivot: a leather grip, a steel crossguard above it, a pommel below."""
    for lod_set, sides in ((tuple(l for l in lods if l == 0), 8), (tuple(l for l in lods if l == 1), 5)):
        if not lod_set:
            continue
        prop.lathe([(0.016, -0.055), (0.017, 0.0), (0.016, 0.055)], sides, "leather", caps=(False, False), lods=lod_set,
                   name="grip", smooth=True)
        prop.lathe([(0.012, -0.095), (0.024, -0.085), (0.024, -0.065), (0.012, -0.055)], sides, "steel", caps=(True, True),
                   lods=lod_set, name="pommel")
    prop.box((0, 0.064, 0), (0.2, 0.018, 0.03), "steel", lods=lods, name="crossguard")


def blade(prop, length, lods):
    """A double-edged blade from the crossguard up, narrowing to a point (a diamond turned in the blade's plane)."""
    start, tip = 0.073, 0.073 + length
    prop.box((0, (start + tip - 0.04) / 2, 0), (0.042, tip - 0.04 - start, 0.006), "steel", lods=lods, name="blade")
    prop.box((0, tip - 0.04, 0), (0.0297, 0.0297, 0.006), "steel", rotate=(0, 0, 45), lods=lods, name="point")


def build(prop, kind, length, span=0.0):
    if kind == "sword":
        hilt(prop, (0, 1))
        blade(prop, length, (0, 1))
        prop.box((0, 0.0, 0), (0.03, 0.19, 0.02), "leather", lods=(2,), name="hilt")
        prop.box((0, 0.073 + length / 2, 0), (0.04, length, 0.008), "steel", lods=(2,), name="blade")
        prop.collide((0, (0.073 + length - 0.095) / 2, 0), (0.1, (length + 0.17) / 2, 0.02))
    elif kind == "sheathed":
        # The hilt out of a leather scabbard with a steel chape at its tip and a locket at its mouth.
        hilt(prop, (0, 1))
        top, bottom = 0.075, 0.075 + length + 0.02
        prop.box((0, (top + bottom) / 2, 0), (0.056, bottom - top, 0.026), "leather", lods=(0, 1), name="scabbard")
        prop.box((0, top + 0.03, 0), (0.062, 0.05, 0.03), "steel", lods=(0,), name="locket")
        prop.box((0, bottom - 0.035, 0), (0.062, 0.07, 0.03), "steel", lods=(0, 1), name="chape")
        prop.box((0, 0.0, 0), (0.03, 0.19, 0.02), "leather", lods=(2,), name="hilt")
        prop.box((0, (top + bottom) / 2, 0), (0.056, bottom - top, 0.026), "leather", lods=(2,), name="scabbard")
        prop.collide((0, (bottom - 0.095) / 2, 0), (0.1, (bottom + 0.095) / 2, 0.02))
    elif kind == "blackjack":
        # A leather cosh: a slim handle swelling into a lead-weighted head, a cord loop at the butt.
        profile = [(0.012, -0.07), (0.014, -0.06), (0.014, 0.05), (0.024, 0.1), (0.03, length - 0.1),
                   (0.026, length - 0.08), (0.016, length - 0.07)]
        prop.lathe(profile, 8, "leather", caps=(True, True), lods=(0,), name="cosh", smooth=True)
        prop.lathe(profile, 5, "leather", caps=(True, True), lods=(1,), name="cosh", smooth=True)
        prop.box((0, -0.085, 0), (0.006, 0.03, 0.03), "cord", lods=(0,), name="loop")
        prop.lathe([(0.014, -0.07), (0.028, length - 0.07)], 4, "leather", caps=(True, True), lods=(2,), name="cosh")
    elif kind == "crossbow":
        # A hand crossbow held like a pistol: a wooden grip down from the stock, the stock forward along -Z, a steel
        # prod across its front, a cord between the prod's tips and the nut, an iron trigger under the stock.
        top = 0.065
        prop.box((0, 0.0, 0.02), (0.03, 0.11, 0.04), "wood_dark", rotate=(-12, 0, 0), lods=(0, 1), name="grip")
        front = -(length - 0.1)
        prop.box((0, top, (0.1 + front) / 2), (0.036, 0.034, length), "wood_dark", grain="z", lods=(0, 1), name="stock")
        prod_z = front + 0.03
        half = span / 2
        for side in (-1, 1):
            # Each limb sweeps back a little from the middle towards its tip.
            prop.box((side * half / 2, top + 0.01, prod_z + 0.012), (half, 0.022, 0.018), "steel", rotate=(0, side * 6, 0),
                     lods=(0, 1), name="prod")
            tip_x, tip_z = side * (half - 0.01), prod_z + 0.03
            nut_x, nut_z = 0.0, front + 0.24
            mid_x, mid_z = (tip_x + nut_x) / 2, (tip_z + nut_z) / 2
            dx, dz = nut_x - tip_x, nut_z - tip_z
            reach = math.hypot(dx, dz)
            yaw = math.degrees(math.atan2(dx, dz))
            prop.box((mid_x, top + 0.02, mid_z), (0.004, 0.004, reach), "cord", rotate=(0, yaw, 0), grain="z", lods=(0,),
                     name="string")
        prop.box((0, top + 0.022, front + 0.24), (0.02, 0.012, 0.024), "iron", lods=(0,), name="nut")
        prop.box((0, top - 0.03, 0.045), (0.008, 0.035, 0.012), "iron", lods=(0,), name="trigger")
        prop.box((0, top, (0.1 + front) / 2), (0.036, 0.034, length), "wood_dark", grain="z", lods=(2,), name="stock")
        prop.box((0, top + 0.01, prod_z), (span, 0.022, 0.02), "steel", lods=(2,), name="prod")
        prop.box((0, 0.0, 0.02), (0.03, 0.11, 0.04), "wood_dark", lods=(2,), name="grip")
        prop.collide((0, 0.03, (0.1 + front) / 2), (half, 0.06, length / 2))
