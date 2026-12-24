"""The crypt's stonework: a carved sarcophagus (a moulded plinth, panelled sides between corner posts, a heavy lid with a
raised cross, pushed a hand's breadth off its seat), and a corbel: the stone bracket on a wall that a cluster of candles
stands on (its back at +Z against the wall). The reliquary is
a house-shaped silver casket on feet, brass along its ridge and edges, 35 x 30 x 25 cm."""

FAMILY = "tomb"
BUDGET = "furniture"
VARIANTS = {"sarcophagus": {"kind": "sarcophagus"}, "corbel": {"kind": "corbel"},
            "reliquary": {"kind": "reliquary"}}

STONE = "stone_carved"


def sarcophagus(prop):
    """1.2 x 2.4 m, 1.0 m high: the box the catacombs always had."""
    def slab(y, height, w, d, lods, name):
        prop.box((0, y + height / 2, 0), (w, height, d), STONE, lods=lods, name=name, aligned=True)

    slab(0.0, 0.1, 1.2, 2.4, (0, 1, 2), "plinth")
    slab(0.1, 0.05, 1.12, 2.32, (0, 1), "plinth_moulding")
    slab(0.15, 0.6, 0.98, 2.18, (0, 1, 2), "chest")
    slab(0.75, 0.05, 1.08, 2.28, (0, 1), "rim")
    for x in (-0.5, 0.5):
        for z in (-1.1, 1.1):
            prop.box((x, 0.45, z), (0.11, 0.6, 0.11), STONE, lods=(0, 1), name="post", aligned=True)
    # Panels: three pointed arches of a frame along each side, one at each end, in shallow relief.
    for x in (-0.5, 0.5):
        for z in (-0.36, 0.36):
            prop.box((x, 0.45, z), (0.06, 0.6, 0.08), STONE, lods=(0,), name="mullion", aligned=True)
        for z in (-0.72, 0.0, 0.72):
            for side in (-1, 1):
                prop.box((x, 0.66, z + side * 0.14), (0.05, 0.05, 0.34), STONE, rotate=(side * 32, 0, 0), lods=(0,), name="arch")
            prop.box((x, 0.38, z), (0.04, 0.3, 0.05), STONE, lods=(0,), name="cross_stem")
            prop.box((x, 0.44, z), (0.04, 0.05, 0.18), STONE, lods=(0,), name="cross_arm")
    for z in (-1.1, 1.1):
        for side in (-1, 1):
            prop.box((side * 0.16, 0.65, z), (0.38, 0.05, 0.05), STONE, rotate=(0, 0, -side * 32), lods=(0,), name="arch")
        prop.box((0, 0.36, z), (0.05, 0.32, 0.04), STONE, lods=(0,), name="cross_stem")
        prop.box((0, 0.42, z), (0.2, 0.05, 0.04), STONE, lods=(0,), name="cross_arm")
    # The lid: two steps, a raised cross along it (4 mm proud, so what lies on the lid lies flat).
    prop.box((0.01, 0.86, 0.02), (1.18, 0.12, 2.36), STONE, rotate=(0, 1.2, 0), name="lid")
    prop.box((0.01, 0.955, 0.02), (1.02, 0.07, 2.2), STONE, rotate=(0, 1.2, 0), name="lid_top")
    prop.box((0.01, 0.995, 0.08), (0.12, 0.01, 1.7), STONE, rotate=(0, 1.2, 0), lods=(0, 1), name="lid_cross")
    prop.box((0.01, 0.995, 0.5), (0.62, 0.01, 0.12), STONE, rotate=(0, 1.2, 0), lods=(0, 1), name="lid_cross")
    prop.collide((0, 0.5, 0), (0.6, 0.5, 1.2))


def reliquary(prop):
    w, d, eaves = 0.32, 0.2, 0.15
    for x in (-1, 1):
        for z in (-1, 1):
            prop.box((x * (w / 2 - 0.02), 0.0125, z * (d / 2 - 0.02)), (0.03, 0.025, 0.03), "brass", lods=(0,), name="foot")
    prop.box((0, 0.035, 0), (0.35, 0.02, 0.25), "brass", lods=(0, 1), name="base")
    prop.box((0, (0.025 + eaves) / 2, 0), (w, eaves - 0.025, d), "silver", lods=(0, 1), name="body")
    prop.box((0, eaves / 2, 0), (w, eaves, d), "silver", lods=(2,), name="body")
    prop.box((0, eaves, 0), (0.34, 0.012, 0.225), "brass", lods=(0,), name="eaves")
    for side in (-1, 1):  # the roof's two slopes
        prop.box((0, eaves + 0.058, side * 0.054), (0.33, 0.01, 0.155), "silver", rotate=(side * 45, 0, 0), name="roof")
    for x in (-w / 2 + 0.004, w / 2 - 0.004):  # its gables
        for n, half in enumerate((0.095, 0.062, 0.03)):
            prop.box((x, eaves + 0.015 + n * 0.032, 0), (0.008, 0.032, half * 2), "silver", lods=(0, 1), name="gable")
    prop.box((0, 0.27, 0), (0.35, 0.014, 0.014), "brass", lods=(0, 1), name="ridge")
    prop.box((0, 0.289, 0), (0.012, 0.024, 0.012), "brass", lods=(0,), name="finial")
    for z in (-1, 1):  # little pillars and a cross on each long side
        for x in (-0.15, -0.075, 0.075, 0.15):
            prop.box((x, 0.095, z * 0.102), (0.012, 0.1, 0.01), "brass", lods=(0,), name="pillar")
        prop.box((0, 0.095, z * 0.102), (0.012, 0.08, 0.008), "brass", lods=(0,), name="cross")
        prop.box((0, 0.108, z * 0.102), (0.05, 0.012, 0.008), "brass", lods=(0,), name="cross")
    prop.collide((0, 0.15, 0), (0.175, 0.15, 0.125))


def build(prop, kind):
    if kind == "reliquary":
        reliquary(prop)
        return
    if kind == "sarcophagus":
        sarcophagus(prop)
        return
    prop.box((0, 0.27, 0), (0.34, 0.06, 0.26), STONE, name="shelf")
    prop.box((0, 0.2, 0.02), (0.28, 0.08, 0.22), STONE, lods=(0, 1), name="ovolo")
    prop.box((0, 0.115, 0.05), (0.22, 0.09, 0.16), STONE, name="stem")
    prop.box((0, 0.035, 0.08), (0.16, 0.07, 0.1), STONE, lods=(0, 1, 2), name="foot")
