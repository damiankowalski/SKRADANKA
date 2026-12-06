"""Fences 2 m long between posts (a vineyard's trellis row 3 m): pointed pickets on two rails, a rough post and
rail, an iron railing with spiked bars, and the vineyard's posts and wires. The fence runs along X; its face is
towards -Z; the pivot is the middle of its foot."""

FAMILY = "fence"
BUDGET = "furniture"
VARIANTS = {
    "picket": {"kind": "picket", "length": 2.0, "height": 1.1},
    "rail": {"kind": "rail", "length": 2.0, "height": 1.2},
    "railing": {"kind": "railing", "length": 2.0, "height": 1.2},
    "trellis": {"kind": "trellis", "length": 3.0, "height": 1.8},
}


def build(prop, kind, length, height):
    half = length / 2
    if kind == "railing":
        bar = 0.022
        for y in (0.12, height - 0.12):
            prop.box((0, y, 0), (length, 0.04, 0.03), "iron", grain="x", lods=(0, 1, 2), name="bar")
        count = 13
        for n in range(count):
            x = -half + 0.08 + (length - 0.16) * n / (count - 1)
            prop.box((x, (height - 0.06) / 2, 0), (bar, height - 0.06, bar), "iron", grain="y", lods=(0, 1), name="upright")
            prop.box((x, height - 0.04, 0), (0.05, 0.05, bar), "iron", rotate=(0, 0, 45), lods=(0,), name="spike")
        for x in (-half + 0.03, half - 0.03):
            prop.box((x, height / 2, 0), (0.06, height, 0.06), "iron", grain="y", lods=(0, 1, 2), name="post")
        return
    post = 0.1 if kind != "trellis" else 0.09
    for x in (-half + post / 2, half - post / 2):
        prop.box((x, height / 2, 0), (post, height, post), "wood_dark", grain="y", lods=(0, 1, 2), name="post")
    if kind == "trellis":
        for y in (0.6, 1.0, 1.4):
            prop.box((0, y, 0), (length - post, 0.008, 0.008), "iron", grain="x", lods=(0, 1), name="wire")
        return
    rails = (0.3, 0.8) if kind == "picket" else (0.35, 0.75, 1.1)
    back = 0.035 if kind == "picket" else 0.0
    for y in rails:
        prop.box((0, y, back), (length - post, 0.08, 0.035), "wood_dark" if kind == "rail" else "wood", grain="x",
                 lods=(0, 1, 2), name="rail")
    if kind == "picket":
        count = 12
        pitch = (length - 2 * post) / count
        for n in range(count):
            x = -half + post + pitch * (n + 0.5)
            top = height - 0.05
            prop.box((x, (top - 0.05) / 2 + 0.05, 0), (0.08, top - 0.05, 0.02), "wood", grain="y", board=True, lods=(0, 1),
                     name="picket")
            prop.box((x, top, 0), (0.0566, 0.0566, 0.02), "wood", rotate=(0, 0, 45), lods=(0,), name="point")
