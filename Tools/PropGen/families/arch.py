"""Arched openings in a stone wall: a ring of dressed voussoirs (a keystone at the crown) over jambs of dressed quoins,
the wall's rubble around them. Built in Blender (ENGINE = "blender"): every dressed block is bevelled, so its edges
catch the light. "round" is a semicircle (passages, the cloister), "pointed" two arcs meeting at a point (the
church), "passage" a wide low semicircle in dark stone (the catacombs). Like the kit's walls the wall runs along X,
0.3 m thick, its faces towards -Z and +Z; the pivot is the middle of its foot. Openings pass the navmesh and the
thief (1.6 m wide or more, the springing at 1.8 m or more)."""

import math

FAMILY = "arch"
BUDGET = "big"
ENGINE = "blender"
VARIANTS = {
    "round": {"shape": "round", "length": 4.0, "span": 1.6, "springing": 2.0, "wall": "stone", "voussoirs": 9},
    "pointed": {"shape": "pointed", "length": 4.0, "span": 1.6, "springing": 2.0, "wall": "stone_dark", "voussoirs": 4},
    "passage": {"shape": "round", "length": 4.0, "span": 2.4, "springing": 1.8, "wall": "stone_dark", "voussoirs": 11},
}

HEIGHT = 4.0
THICK = 0.3
RING = 0.34        # the voussoirs' depth across the arch
PROUD = 0.04       # dressed stone stands this much proud of the wall, front and back
BEVEL = 0.025
QUOINS = (0.32, 0.46)   # a jamb's blocks alternate short and long into the wall
COURSE = 0.5            # a quoin's height


def ring(shape, span, springing, voussoirs, radius_step=0.0):
    """The arch's blocks as convex polygons in the wall's plane, left to right, and the extrados as a polyline (the
    voussoirs' outer edges, left to right). `voussoirs`: blocks of a round arch, or per side of a pointed one."""
    r = span / 2 + radius_step
    blocks, outline = [], []
    if shape == "round":
        for n in range(voussoirs):
            a0, a1 = math.pi * (1 - n / voussoirs), math.pi * (1 - (n + 1) / voussoirs)
            inner = [(r * math.cos(a), springing + r * math.sin(a)) for a in (a0, a1)]
            outer = [((r + RING) * math.cos(a), springing + (r + RING) * math.sin(a)) for a in (a0, a1)]
            blocks.append([inner[0], outer[0], outer[1], inner[1]][::-1])
            outline += [outer[0]] if n == 0 else []
            outline.append(outer[1])
        return blocks, outline
    # Pointed (equilateral): each side an arc of radius `span` around the opposite springing point.
    radius = span + radius_step
    centre = span / 2
    top_inner = math.acos(-centre / radius) if radius > 0 else math.pi / 2  # angle (from the right centre) at x = 0
    left = []
    for n in range(voussoirs):
        a0 = math.pi + (top_inner - math.pi) * n / voussoirs
        a1 = math.pi + (top_inner - math.pi) * (n + 1) / voussoirs
        inner = [(centre + radius * math.cos(a), springing + radius * math.sin(a)) for a in (a0, a1)]
        outer = [(centre + (radius + RING) * math.cos(a), springing + (radius + RING) * math.sin(a)) for a in (a0, a1)]
        left.append([inner[0], outer[0], outer[1], inner[1]][::-1])
    # The keystone: from the last joints of both sides up to the extrados' point.
    apex_inner = (0.0, springing + math.sqrt(radius ** 2 - centre ** 2))
    apex_outer = (0.0, springing + math.sqrt((radius + RING) ** 2 - centre ** 2))
    last = left[-1]
    joint_outer = last[1]  # outer point of the last joint (the polygon runs inner1, outer1, outer0, inner0)
    keystone = [apex_inner, (-joint_outer[0], joint_outer[1]), apex_outer, joint_outer]
    right = [[(-x, y) for x, y in reversed(block)] for block in reversed(left)]
    blocks = left + [keystone] + right
    outline = [block[2] for block in left] + [joint_outer, apex_outer, (-joint_outer[0], joint_outer[1])]
    outline += [block[1] for block in right]
    return blocks, outline


def build(kit, shape, length, span, springing, wall, voussoirs):
    half = length / 2
    w = span / 2
    for lods, count in (((0, 1), voussoirs), ((2,), max(3, voussoirs // 3) if shape == "round" else 1)):
        blocks, outline = ring(shape, span, springing, count)
        for block in blocks:
            kit.prism(block, THICK + 2 * PROUD, "dressed" if lods != (2,) else wall, bevel=BEVEL if lods == (0, 1) else 0,
                      lods=lods, name="voussoir")
        # The rubble above the ring: one strip over each edge of the extrados, up to the wall's top.
        start = outline[0]
        for a, b in zip(outline, outline[1:]):
            if b[0] - a[0] > 1e-6:
                kit.prism([a, b, (b[0], HEIGHT), (a[0], HEIGHT)], THICK, wall, lods=lods, name="wall")
        # The wall beside the arch: above the springing out to the ends, and below it beside the jambs.
        for sign in (-1, 1):
            x_out = abs(start[0])
            kit.block((sign * (half + x_out) / 2, (springing + HEIGHT) / 2, 0), (half - x_out, HEIGHT - springing, THICK),
                      wall, lods=lods, name="wall")
            inner = w + (QUOINS[0] * 0.5 if lods != (2,) else 0.0)
            kit.block((sign * (half + inner) / 2, springing / 2, 0), (half - inner, springing, THICK), wall, lods=lods,
                      name="wall")
    # The jambs: quoins in courses, alternately short and long into the wall, standing proud like the voussoirs.
    courses = max(1, round(springing / COURSE))
    height = springing / courses
    for sign in (-1, 1):
        for n in range(courses):
            depth = QUOINS[n % 2]
            kit.block((sign * (w + depth / 2), height * (n + 0.5), 0), (depth, height, THICK + 2 * PROUD), "dressed",
                      bevel=BEVEL, lods=(0, 1), name="quoin")
    # Collision: the wall beside the opening, and over it in steps following the arch.
    for sign in (-1, 1):
        kit.collide((sign * (half + w) / 2, HEIGHT / 2, 0), ((half - w) / 2, HEIGHT / 2, THICK / 2))
    steps = 4
    for n in range(steps):
        x0, x1 = -w + span * n / steps, -w + span * (n + 1) / steps
        low = min(intrados(shape, span, springing, x) for x in (x0, x1))
        # A centimetre wider than its step, so no ray slips between two boxes.
        kit.collide(((x0 + x1) / 2, (low + HEIGHT) / 2, 0), ((x1 - x0) / 2 + 0.01, (HEIGHT - low) / 2, THICK / 2))


def intrados(shape, span, springing, x):
    """The opening's height at x."""
    if shape == "round":
        r = span / 2
        return springing + math.sqrt(max(r * r - x * x, 0.0))
    centre = span / 2
    return springing + math.sqrt(max(span * span - (centre + abs(x)) ** 2, 0.0))
