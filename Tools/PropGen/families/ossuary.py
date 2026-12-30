"""The ossuary's furniture where candles light it, to look at closely: `bones`' shelf of skulls and its burial niche again,
their skulls rounder and of stained bone, no two set the same way, and gaps where one is missing."""

from families import bones
from propgen import shape

FAMILY = "ossuary"
BUDGET = "masonry"
KIT = ("shape.py", "../families/bones.py")
VARIANTS = {"shelf": {"kind": "shelf"}, "niche": {"kind": "niche"}}

NEAR = ((12, 20), (8, 11), (4, 5))    # a skull in the front row: rings, sides
BEHIND = ((9, 13), (5, 8), (3, 4))    # one behind it
SPACE = 0.166                         # metres from skull to skull


def row(prop, count, y, z, lod, detail, gaps=(), spread=22):
    for n in range(count):
        r = prop.random
        yaw, tilt, roll, size = r.uniform(-spread, spread), r.uniform(-6, 5), r.uniform(-9, 9), r.uniform(0.88, 1.04)
        x, back = (n - (count - 1) / 2) * SPACE + r.uniform(-0.008, 0.008), r.uniform(-0.012, 0.02)
        if n not in gaps:
            bones.skull(prop, detail[lod], (lod,), (x, y, z + back), yaw, tilt, roll, size, material="bone_old")


def build(prop, kind):
    for lod in range(3):
        seed = prop.random.getstate()
        if kind == "niche":
            for index, y in enumerate((0.46, 0.92)):
                prop.box((0, y, 0), (0.69, 0.08, 0.32), "stone_dark", lods=(lod,), name="ledge")
                row(prop, 4, y + 0.04, 0.02, lod, NEAR, gaps=() if index else (2,))
            bones.bone_ends(prop, 0.67, 0.0, 7, -0.1, 0.14, lod)
        else:
            w, h, d = 1.6, 2.0, 0.6
            for x in (-w / 2 + 0.06, w / 2 - 0.06):
                prop.box((x, h / 2, 0), (0.12, h, d), "dressed_grey", lods=(lod,), name="side", aligned=True)
            prop.box((0, h / 2, d / 2 - 0.03), (w - 0.24, h, 0.06), "stone_dark", lods=(lod,), name="back", aligned=True)
            for y in (0.06, 0.56, 1.0, 1.44, 1.94):
                prop.box((0, y, -0.03), (w - 0.24, 0.12, d - 0.06), "dressed_grey", lods=(lod,), name="board", aligned=True)
            bones.bone_ends(prop, w - 0.3, 0.12, 6, -0.22, 0.2, lod)
            for y, gaps in ((0.62, (5,)), (1.06, ()), (1.5, (1, 6))):
                row(prop, 8, y, -0.12, lod, NEAR, gaps)
                if lod < 2:  # behind and higher, seen between the first ones' crowns
                    row(prop, 7, y + 0.09, 0.09, lod, BEHIND)
        if lod < 2:
            prop.random.setstate(seed)
    if kind == "shelf":
        prop.collide((0, 1.0, 0), (0.8, 1.0, 0.3))
    else:
        prop.collide((0, 0.5, 0), (0.345, 0.5, 0.16))
