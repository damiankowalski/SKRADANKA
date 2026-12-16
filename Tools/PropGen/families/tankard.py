"""Tankards for the tavern's tables: a staved wooden one with two iron hoops, and a pewter one with a hinged lid
standing open. Open at the top with a wall of real thickness (README, "Open vessels"); the handle on +X."""

import math

FAMILY = "tankard"
BUDGET = "clutter"
VARIANTS = {
    "wood": {"height": 0.15, "bottom": 0.05, "top": 0.044, "material": "wood_dark", "staves": 12, "lid": False},
    "pewter": {"height": 0.14, "bottom": 0.048, "top": 0.042, "material": "pewter", "staves": 16, "lid": True},
}

WALL = 0.006


def build(prop, height, bottom, top, material, staves, lid):
    board = material.startswith("wood")
    for lods, sides in (((0,), staves), ((1,), max(8, staves // 2))):
        prop.lathe([(bottom, 0.0), (top, height)], sides, material, board=board, caps=(True, False), lods=lods,
                   name="body", smooth=not board)
        floor = 0.012
        prop.lathe([(bottom - WALL, floor), (top - WALL, height)], sides, material, board=board, caps=(True, False),
                   inside=True, lods=lods, name="inside")
        prop.lathe([(top, height), (top - WALL, height)], sides, material, lods=lods, name="rim")
    prop.lathe([(bottom, 0.0), (top, height)], 6, material, caps=(True, True), lods=(2,), name="body")
    if board:
        for t in (0.15, 0.85):
            r = bottom + (top - bottom) * t + 0.002
            prop.lathe([(r, height * t - 0.007), (r, height * t + 0.007)], staves, "iron", lods=(0,), name="hoop")
    else:
        # A moulded foot ring.
        prop.lathe([(bottom + 0.004, 0.0), (bottom + 0.004, 0.012)], staves, "pewter", lods=(0,), name="foot")
    # The handle: a strap from under the rim out and down to the lower body, as an arc of short bars.
    reach = 0.045
    hm = material if not board else "wood_dark"
    points = []
    for n in range(7):
        a = math.pi * n / 6
        points.append((top + reach * math.sin(a) * 0.9, height * 0.85 - height * 0.6 * n / 6 + 0.012 * math.sin(a)))
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        length = math.hypot(x1 - x0, y1 - y0)
        prop.box(((x0 + x1) / 2, (y0 + y1) / 2, 0), (length + 0.004, 0.01, 0.018), hm,
                 rotate=(0, 0, math.degrees(math.atan2(y1 - y0, x1 - x0))), lods=(0, 1), name="handle")
    prop.box((top + reach * 0.5, height * 0.55, 0), (reach, height * 0.6, 0.018), hm, lods=(2,), name="handle")
    if lid:
        # The lid stands open over the handle: a disc tilted back on its hinge, a thumb-piece behind it.
        hinge = (top - 0.004, height + 0.006, 0)
        prop.box((hinge[0], hinge[1] + 0.012, 0), (0.012, 0.03, 0.02), "pewter", lods=(0,), name="thumb")
        prop.lathe([(top + 0.004, -0.003), (top + 0.004, 0.003)], staves, "pewter", caps=(True, True),
                   centre=(hinge[0] - (top + 0.004) * math.cos(math.radians(70)), hinge[1] + (top + 0.004) * math.sin(math.radians(70)), 0),
                   rotate=(0, 0, -70), lods=(0,), name="lid")
    prop.collide((0, height / 2, 0), (bottom, height / 2, bottom))
