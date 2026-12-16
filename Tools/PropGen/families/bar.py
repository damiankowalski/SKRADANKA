"""A tavern's bar counter: a thick top of dark boards overhanging the customers' side, a front of upright planks over a
plinth, a brass foot rail on iron brackets, and an open back with a shelf for the barmaid's jugs. The customers' side
faces -Z; the barmaid stands on +Z."""

FAMILY = "bar"
BUDGET = "furniture"
VARIANTS = {
    "counter": {"length": 3.0},
    "short": {"length": 1.4},
}

HEIGHT = 1.05      # the top's upper face
DEPTH = 0.6        # front to back under the top
TOP = 0.06         # the top's thickness
OVERHANG = 0.08    # the top past the front
PLANK = 0.15       # the front's planks
PLINTH = 0.1


def build(prop, length):
    half = length / 2
    front = -DEPTH / 2
    top_y = HEIGHT - TOP / 2
    top_depth = DEPTH + OVERHANG
    top_z = (front - OVERHANG + DEPTH / 2) / 2
    # The top: boards along the counter, side by side front to back.
    boards = max(2, round(top_depth / 0.16))
    width = top_depth / boards
    for b in range(boards):
        z = front - OVERHANG + width * (b + 0.5)
        prop.box((0, top_y, z), (length + 0.04, TOP, width - 0.003), "wood_dark", grain="x", board=True, lods=(0,),
                 name="top")
    prop.box((0, top_y, top_z), (length + 0.04, TOP, top_depth), "wood_dark", grain="x", lods=(1, 2), name="top")
    # The front: upright planks between the plinth and the top, a rail under the top's edge.
    body = HEIGHT - TOP - PLINTH
    planks = max(2, round(length / PLANK))
    pw = length / planks
    for p in range(planks):
        prop.box((-half + pw * (p + 0.5), PLINTH + body / 2, front + 0.012), (pw - 0.004, body, 0.024), "wood",
                 grain="y", board=True, lods=(0,), name="plank")
    prop.box((0, PLINTH + body / 2, front + 0.012), (length, body, 0.024), "wood", grain="x", lods=(1,), name="front")
    prop.box((0, HEIGHT - TOP - 0.04, front - 0.006), (length, 0.08, 0.036), "wood_dark", grain="x", lods=(0, 1),
             name="rail")
    prop.box((0, PLINTH / 2, front + 0.02), (length + 0.02, PLINTH, 0.05), "wood_dark", grain="x", lods=(0, 1),
             name="plinth")
    # The ends: solid side panels, front to back.
    for side in (-1, 1):
        prop.box((side * (half - 0.015), (HEIGHT - TOP) / 2, 0), (0.03, HEIGHT - TOP, DEPTH), "wood", grain="y",
                 lods=(0, 1), name="end")
    # The back: a shelf at knee height on the barmaid's side, a rail behind the top.
    prop.box((0, 0.45, 0.05), (length - 0.06, 0.03, DEPTH - 0.14), "wood", grain="x", lods=(0,), name="shelf")
    prop.box((0, 0.04, 0.05), (length - 0.06, 0.03, DEPTH - 0.14), "wood_dark", grain="x", lods=(0,), name="floor")
    prop.box((0, HEIGHT - TOP - 0.05, DEPTH / 2 - 0.02), (length - 0.06, 0.1, 0.04), "wood_dark", grain="x", lods=(0,),
             name="back_rail")
    # The foot rail: a brass rod along the front on iron brackets.
    rod = front - 0.14
    prop.lathe([(0.018, -half + 0.08), (0.018, half - 0.08)], 8, "brass", centre=(0, 0.2, rod), caps=(True, True),
               rotate=(0, 0, 90), lods=(0,), name="foot_rail")
    prop.box((0, 0.2, rod), (length - 0.16, 0.036, 0.036), "brass", grain="x", lods=(1,), name="foot_rail")
    brackets = max(2, round(length / 1.0) + 1)
    for k in range(brackets):
        x = -half + 0.15 + (length - 0.3) * k / (brackets - 1)
        prop.box((x, 0.2, (rod + front) / 2), (0.02, 0.02, front - rod), "iron", grain="z", lods=(0,), name="bracket")
    # Far away: the counter as a block under its top.
    prop.box((0, (HEIGHT - TOP) / 2, 0), (length, HEIGHT - TOP, DEPTH), "wood", grain="x", lods=(2,), name="body")
    prop.collide((0, HEIGHT / 2, top_z), (half + 0.02, HEIGHT / 2, top_depth / 2))
