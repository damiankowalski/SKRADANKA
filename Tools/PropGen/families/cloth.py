"""Cloth and soft furnishings, built in Blender (ENGINE = "blender"), modelled in their resting shape (no cloth
simulation): tablecloths fitted to the kitchen and feast tables (table.py), falling to the floor over their long
sides, a folded blanket, a pillow and a wool rug. A tablecloth stands on the table's pivot, over the table."""

FAMILY = "cloth"
BUDGET = "furniture"
ENGINE = "blender"
VARIANTS = {
    "tablecloth_feast": {"kind": "tablecloth", "size": (2.6, 0.95), "height": 0.78, "material": "linen"},
    "tablecloth_kitchen": {"kind": "tablecloth", "size": (1.6, 0.8), "height": 0.76, "material": "ticking"},
    "blanket_folded": {"kind": "folded", "size": (0.5, 0.36), "height": 0.12, "material": "wool_red"},
    "pillow": {"kind": "pillow", "size": (0.6, 0.38), "height": 0.15, "material": "linen"},
    "rug": {"kind": "rug", "size": (1.6, 1.0), "height": 0.012, "material": "wool_red"},
}

EDGE = 0.02        # the round a tablecloth makes over the table's edge
CLEAR = 0.01       # its fall stands this far off the table's edge
LODS = [{"spacing": (0.08, 0.5), "bend": 2, "hang": 3, "grid": (8, 6)},
        {"spacing": (0.16, 1.0), "bend": 1, "hang": 2, "grid": (4, 4)},
        {"spacing": 10.0, "bend": 1, "hang": 1, "grid": (2, 2)}]


def build(kit, kind, size, height, material):
    length, width = size
    for lod, detail in enumerate(LODS):
        lods = (lod,)
        if kind == "tablecloth":
            # Over the table's top (its edge at size / 2, its top at height) and down its long sides to the floor;
            # the ends lie flush with the table's ends.
            top = height + 0.006
            inset = EDGE - CLEAR
            kit.drape((length, width - 2 * inset), top, (0.0, 0.0, top, top), material, radius=EDGE,
                      folds=(0.06, 0.32), spacing=detail["spacing"], bend=detail["bend"], hang=detail["hang"],
                      lods=lods, name="tablecloth", both=lod < 2)
        elif kind == "folded":
            layers = 3
            for n in range(layers):
                thick = height / layers
                kit.cushion((0.004 * n, thick * (n + 0.5), -0.003 * n), (length - 0.01 * n, thick, width), material,
                            power=8.0, grid=(max(2, detail["grid"][0] - 2), max(2, detail["grid"][1] - 2)),
                            lods=lods, name="fold")
        elif kind == "pillow":
            kit.cushion((0, height / 2, 0), (length, height, width), material, power=2.4, grid=detail["grid"], sag=0.02,
                        lods=lods, name="pillow")
        else:
            kit.cushion((0, height / 2, 0), (length, height, width), material, power=12.0,
                        grid=(max(2, detail["grid"][0] // 2), max(2, detail["grid"][1] // 2)), lods=lods, name="rug")
    if kind == "tablecloth":
        kit.collide((0, height / 2, 0), (length / 2 + CLEAR, height / 2, width / 2 + CLEAR))
    else:
        kit.collide((0, height / 2, 0), (length / 2, height / 2, width / 2))
