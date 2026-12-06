"""Floors laid over the levels' floor slabs: floorboards, stone flags, cobbles and terracotta tiles. A piece is a
slab of its material on the pivot (the middle of its underside); stone and tiles take the prop's own coordinates
(one texture repeat per 2 m), so pieces laid side by side on a 2 m grid continue each other's stones."""

FAMILY = "floor"
BUDGET = "furniture"
VARIANTS = {
    "boards": {"size": (4.0, 2.0), "thick": 0.04, "material": "wood", "boards": 10},
    "boards_dark": {"size": (4.0, 2.0), "thick": 0.04, "material": "wood_dark", "boards": 10},
    "flags": {"size": (4.0, 4.0), "thick": 0.1, "material": "flags", "boards": 0},
    "cobble": {"size": (4.0, 4.0), "thick": 0.1, "material": "cobble", "boards": 0},
    "tiles": {"size": (2.0, 2.0), "thick": 0.05, "material": "tiles", "boards": 0},
}


def build(prop, size, thick, material, boards):
    x, z = size
    if boards:
        # Boards along X, each on one of the texture's boards, a hair apart.
        width = z / boards
        for n in range(boards):
            prop.box((0, thick / 2, -z / 2 + width * (n + 0.5)), (x, thick, width - 0.004), material, grain="x", board=True,
                     lods=(0,), name="board")
        prop.box((0, thick / 2, 0), (x, thick, z), material, grain="x", lods=(1, 2), name="boards")
    else:
        prop.box((0, thick / 2, 0), (x, thick, z), material, aligned=True, name="slab")
