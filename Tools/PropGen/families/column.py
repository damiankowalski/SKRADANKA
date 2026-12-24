"""Columns and piers of dressed stone: a square plinth, a moulded base, a shaft with a slight swell (entasis), a
flared capital under a square abacus. Built in Blender (ENGINE = "blender"): the square blocks are bevelled, the
turned parts shaded round. "round" carries an arcade or a hall's beams (3.6 m, the storey under a 4 m floor with its
beams), "crypt" is short and stout under the catacombs' vaults, "pier" a square pier with chamfered edges."""

FAMILY = "column"
BUDGET = "furniture"
ENGINE = "blender"
VARIANTS = {
    "round": {"height": 3.6, "radius": 0.2, "shaft": "round", "material": "dressed"},
    "crypt": {"height": 2.4, "radius": 0.28, "shaft": "round", "material": "crypt_stone", "trim": "dressed_grey"},
    "pier": {"height": 3.6, "radius": 0.25, "shaft": "square", "material": "dressed"},
}

SEGMENTS = (16, 10, 6)
BEVEL = 0.03


def build(kit, height, radius, shaft, material, trim="dressed"):
    r = radius
    plinth = (r * 3.0, 0.25)       # width, height
    abacus = (r * 3.1, 0.16)
    base_top = plinth[1] + 0.14
    capital_low = height - abacus[1] - 0.22
    # The plinth and the abacus: square dressed blocks.
    kit.block((0, plinth[1] / 2, 0), (plinth[0], plinth[1], plinth[0]), trim, bevel=BEVEL, name="plinth")
    kit.block((0, height - abacus[1] / 2, 0), (abacus[0], abacus[1], abacus[0]), trim, bevel=BEVEL, name="abacus")
    if shaft == "square":
        side = 2 * r
        kit.block((0, plinth[1] + 0.06, 0), (side + 0.1, 0.12, side + 0.1), trim, bevel=BEVEL, lods=(0, 1), name="base")
        kit.block((0, (plinth[1] + height - abacus[1]) / 2, 0), (side, height - abacus[1] - plinth[1], side), material,
                  bevel=0.05, name="shaft")
        kit.block((0, height - abacus[1] - 0.06, 0), (side + 0.1, 0.12, side + 0.1), trim, bevel=BEVEL, lods=(0, 1),
                  name="capital")
    else:
        for lod, segments in enumerate(SEGMENTS):
            lods = (lod,)
            if lod < 2:
                # A moulded base (a torus over a fillet) and a flared capital (the echinus).
                kit.lathe([(r * 1.32, plinth[1]), (r * 1.4, plinth[1] + 0.05), (r * 1.25, base_top - 0.03), (r * 1.08, base_top)],
                          segments, trim, lods, "base")
                kit.lathe([(r * 0.92, capital_low), (r * 1.05, capital_low + 0.08), (r * 1.4, height - abacus[1])],
                          segments, trim, lods, "capital")
            # The shaft swells a little a third of the way up and narrows towards the top.
            bottom = plinth[1] if lod == 2 else base_top
            top = height - abacus[1] if lod == 2 else capital_low
            profile = [(r * f, bottom + (top - bottom) * t) for f, t in ((1.0, 0.0), (1.02, 0.33), (0.96, 0.75), (0.9, 1.0))]
            kit.lathe(profile if lod < 2 else [profile[0], profile[-1]], segments, material, lods, "shaft")
    kit.collide((0, plinth[1] / 2, 0), (plinth[0] / 2, plinth[1] / 2, plinth[0] / 2))
    kit.collide((0, height / 2, 0), (r, height / 2, r))
    kit.collide((0, height - abacus[1] / 2, 0), (abacus[0] / 2, abacus[1] / 2, abacus[0] / 2))
