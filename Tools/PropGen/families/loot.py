"""What the thief comes for, and the bells that call the guard on him: silver plates, a gold goblet, a snuffbox, a
three-armed candelabrum, a jewel box, a signet ring, the mayor's ledger (shut, and open at its last entry), an inkwell, a
purse, a key; an alarm bell on its post. The metals shine a little by themselves, so that loot is found in the dark (Scripts/Loot.lua)."""

import math

from propgen import shape

FAMILY = "loot"
BUDGET = "clutter"
KIT = ("shape.py",)
VARIANTS = {name: {"kind": name} for name in ("plate", "goblet", "snuffbox", "candelabrum", "jewel_box", "ring", "ledger",
                                              "inkwell", "purse", "key", "bell", "hand_bell",
                                              "ledger_open")}
SIDES = (24, 12, 6)


def turned(prop, profile, material, name, sides=SIDES, caps=(True, True), far=None):
    """A turned piece; the far level keeps only the profile's points `far`."""
    for lod, count in enumerate(sides):
        points = [profile[i] for i in far] if lod == 2 and far else profile
        prop.lathe(points, count, material, caps=caps, lods=(lod,), name=name, smooth=lod < 2)


def bell(prop, height, radius, post, arm):
    """A bronze bell on an iron arm from an oak post, its rope hanging by the post."""
    prop.box((0, height / 2, 0), (post, height, post), "wood_dark", name="post")
    prop.box((0, 0.04, 0), (post * 3, 0.08, post * 4), "stone", grain="x", name="footing")
    prop.box((0, height + 0.02, 0), (post * 1.3, 0.04, post * 1.3), "wood_dark", lods=(0, 1), name="cap")
    top = height - 0.02
    prop.box((0, top - 0.02, arm / 2 + 0.03), (0.03, 0.035, arm + 0.06), "iron", lods=(0, 1), name="arm")
    shape.rod(prop, [(0, top - 0.3, post / 2), (0, top - 0.12, post / 2 + arm * 0.3), (0, top - 0.03, arm * 0.75)], [0.011] * 3, 5, "iron", (0,), "brace")
    mouth = top - 0.09 - radius * 2.0
    outer = [(radius, 0), (radius * 0.96, 0.02), (radius * 0.74, radius * 0.6), (radius * 0.62, radius * 1.4), (radius * 0.4, radius * 1.85), (0.02, radius * 2.0)]
    for lod, sides in enumerate((18, 10, 6)):
        points = outer if lod < 2 else [outer[0], outer[3], outer[-1]]
        prop.lathe([(r, mouth + y) for r, y in points], sides, "bronze_bell", centre=(0, 0, arm), caps=(lod > 0, True), lods=(lod,), name="bell", smooth=lod < 2)
    prop.lathe([(r * 0.93, mouth + y) for r, y in outer[:4]], 18, "bronze_bell", centre=(0, 0, arm), inside=True, caps=(False, True), lods=(0,), name="inside", smooth=True)
    shape.rod(prop, [(0, mouth + radius * 1.4, arm), (0, mouth - 0.03, arm)], [0.008, 0.018], 6, "iron", (0,), "clapper")
    shape.rod(prop, [(0, mouth - 0.02, arm), (0.01, mouth - 0.35, arm + 0.01), (0, mouth - 0.8, arm)], [0.007] * 3, 5, "linen", (0, 1), "rope")


def build(prop, kind):
    if kind == "plate":
        turned(prop, [(0.12, 0.0), (0.125, 0.005), (0.17, 0.016), (0.2, 0.026)], "silver_bright", "plate", (28, 14, 8), (True, False), (0, -1))
        turned(prop, [(0.2, 0.026), (0.196, 0.027), (0.142, 0.013), (0.126, 0.01)], "silver_bright", "well", (28, 14, 8), (False, True), (0, -1))
    elif kind == "goblet":
        turned(prop, [(0.05, 0.0), (0.05, 0.006), (0.02, 0.022), (0.009, 0.05), (0.018, 0.075), (0.009, 0.1), (0.014, 0.125), (0.045, 0.145), (0.058, 0.18), (0.06, 0.24)],
               "gold", "goblet", (16, 9, 5), (True, False), (0, 3, 6, -1))
        turned(prop, [(0.02, 0.145), (0.042, 0.153), (0.055, 0.182), (0.057, 0.24)], "gold", "inside", (16, 9, 5), (True, False))
        for lod, sides in enumerate((16, 9)):
            prop.lathe([(0.06, 0.24), (0.057, 0.24)], sides, "gold", lods=(lod,), name="lip")
    elif kind == "snuffbox":
        prop.box((0, 0.021, 0), (0.15, 0.042, 0.1), "gold", name="box")
        prop.box((0, 0.051, 0), (0.144, 0.018, 0.094), "gold", lods=(0, 1), name="lid")
        prop.box((0, 0.045, -0.05), (0.022, 0.018, 0.008), "gold", lods=(0,), name="clasp")
    elif kind == "candelabrum":
        turned(prop, [(0.06, 0.0), (0.06, 0.01), (0.028, 0.028), (0.011, 0.06), (0.02, 0.11), (0.01, 0.15), (0.013, 0.22), (0.009, 0.27)], "silver_bright", "stem", (12, 6, 4), (True, True), (0, 3, -1))
        for x, base in ((-0.1, 0.25), (0.0, 0.27), (0.1, 0.25)):
            if x:
                arc = [(x * (1 - math.cos(math.pi * k / 10)), 0.2 - 0.035 * math.sin(math.pi * k / 5) + 0.05 * (k / 5) ** 2, 0) for k in range(6)]
                shape.rod(prop, arc, [0.007] * 6, 5, "silver_bright", (0,), "arm")
                shape.rod(prop, [arc[0], arc[3], arc[5]], [0.007] * 3, 3, "silver_bright", (1,), "arm")
            for lod, sides in enumerate((8, 5, 3)):
                prop.lathe([(0.01, base), (0.024, base + 0.01), (0.022, base + 0.016)], sides, "silver_bright", centre=(x, 0, 0), caps=(True, True), lods=(lod,), name="pan")
                prop.lathe([(0.0095, base + 0.016), (0.0085, 0.4 if not x else 0.385)], max(3, sides - 3), "wax", centre=(x, 0, 0), caps=(False, True), lods=(lod,), name="candle")
    elif kind == "jewel_box":
        prop.box((0, 0.065, 0), (0.38, 0.11, 0.28), "wood_ebony", grain="x", name="box")
        prop.box((0, 0.158, 0), (0.39, 0.076, 0.29), "wood_ebony", grain="x", name="lid")
        for x in (-0.15, 0.15):
            prop.box((x, 0.1, 0), (0.024, 0.2, 0.3), "gold", lods=(0, 1), name="band")
        prop.box((0, 0.12, -0.146), (0.05, 0.06, 0.01), "gold", lods=(0, 1), name="lock")
        for x in (-0.17, 0.17):
            for z in (-0.12, 0.12):
                prop.box((x, 0.006, z), (0.04, 0.012, 0.04), "gold", lods=(0, 1), name="foot")
        prop.box((0, 0.006, 0), (0.3, 0.012, 0.2), "wood_ebony", lods=(2,), name="base")
    elif kind == "ring":
        ring = [(0.024 * math.cos(2 * math.pi * k / 14), 0.0045, 0.024 * math.sin(2 * math.pi * k / 14)) for k in range(15)]
        shape.rod(prop, ring, [0.0045] * 15, 5, "gold", (0,), "band")
        shape.rod(prop, ring[::2], [0.0045] * 8, 3, "gold", (1,), "band")
        prop.box((0.026, 0.009, 0), (0.012, 0.018, 0.022), "gold", lods=(0, 1), name="seal")
        prop.box((0, 0.006, 0), (0.05, 0.012, 0.05), "gold", lods=(2,), name="ring")
    elif kind == "ledger":
        for y in (0.005, 0.075):
            prop.box((0, y, 0), (0.3, 0.01, 0.4), "leather", grain="z", name="cover")
        prop.box((-0.146, 0.04, 0), (0.012, 0.08, 0.4), "leather", grain="z", name="spine")
        prop.box((-0.004, 0.04, 0), (0.276, 0.06, 0.38), "paper", grain="z", name="pages")
        for z in (-0.12, 0.12):
            prop.box((0.1, 0.0815, z), (0.1, 0.004, 0.03), "brass", lods=(0,), name="strap")
            prop.box((0.152, 0.04, z), (0.005, 0.08, 0.03), "brass", lods=(0,), name="clasp")
    elif kind == "ledger_open":
        # The same book lying open at its last entry: written pages, the last of them half empty, a red wax seal on it.
        for side in (-1, 1):
            prop.box((side * 0.142, 0.005, 0), (0.284, 0.01, 0.4), "leather", grain="z", name="cover")
            prop.box((side * 0.134, 0.026, 0), (0.266, 0.034, 0.376), "paper", rotate=(0, 0, side * -3.0), grain="z", lods=(0, 1), name="pages")
            for n in range(13):
                if side > 0 and n > 6:
                    continue
                long = 0.2 if n % 3 != 2 else 0.12
                x = side * 0.134 - (0.2 - long) / 2
                y = 0.0436 - math.sin(math.radians(3.0)) * (x - side * 0.134) * side
                prop.box((x, y, -0.15 + 0.024 * n), (long, 0.001, 0.005), "ink", rotate=(0, 0, side * -3.0), lods=(0,), name="line")
        prop.box((0, 0.021, 0), (0.532, 0.032, 0.376), "paper", grain="z", lods=(2,), name="pages")
        prop.lathe([(0.019, 0.0), (0.017, 0.005)], 10, "leather_red", centre=(0.17, 0.0405, 0.09), rotate=(0, 0, -3.0), caps=(False, True), lods=(0,), name="seal")
        prop.box((0.02, 0.046, 0.12), (0.012, 0.002, 0.2), "velvet_red", rotate=(0, 8, 0), lods=(0,), name="ribbon")
    elif kind == "inkwell":
        turned(prop, [(0.04, 0.0), (0.04, 0.012), (0.03, 0.03), (0.036, 0.055), (0.02, 0.074), (0.022, 0.082)], "gold", "well", (16, 10, 6), (True, True), (0, 3, -1))
        shape.rod(prop, [(0.004, 0.06, 0), (0.028, 0.15, 0.01), (0.07, 0.24, 0.02)], [0.0025, 0.006, 0.002], 4, "linen", (0, 1), "quill")
    elif kind == "purse":
        turned(prop, [(0.02, 0.0), (0.058, 0.02), (0.066, 0.055), (0.045, 0.1), (0.018, 0.122), (0.034, 0.155)], "leather", "purse", (12, 8, 5), (True, True), (0, 2, 4))
        turned(prop, [(0.021, 0.117), (0.021, 0.127)], "gold", "string", (10, 6, 4), (True, True))
    elif kind == "key":
        ring = [(0.0, 0.112 + 0.022 * math.sin(2 * math.pi * k / 10), 0.022 * math.cos(2 * math.pi * k / 10)) for k in range(11)]
        shape.rod(prop, ring, [0.0045] * 11, 5, "brass", (0,), "bow")
        shape.rod(prop, ring[::2], [0.0045] * 6, 3, "brass", (1,), "bow")
        prop.box((0, 0.112, 0), (0.008, 0.045, 0.045), "brass", lods=(2,), name="bow")
        shape.rod(prop, [(0, 0.09, 0), (0, 0.0, 0)], [0.005, 0.005], 4, "brass", (0, 1, 2), "shank")
        for y, depth in ((0.008, 0.026), (0.028, 0.02)):
            prop.box((0, y, depth / 2), (0.006, 0.013, depth), "brass", lods=(0,), name="bit")
    elif kind == "bell":
        bell(prop, 2.4, 0.18, 0.15, 0.3)
    else:
        bell(prop, 2.0, 0.12, 0.1, 0.22)
