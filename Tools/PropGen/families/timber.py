"""Half-timbered upper storeys for the town's houses (docs/research/StreetBrief.md, its concept art
Textures/Pictures/concept_street.png): lime plaster between dark oak posts, rails and braces, and the jetty they stand
on, a bressumer beam over the ends of the floor's joists, which carries the upper storey out over the street.

Like the kit's walls (wall.py) a piece runs along X, its faces towards -Z (the street) and +Z, the pivot the middle of
its foot, 0.3 m thick. An upper storey is 3 m high and stands on a jetty (`jetty_4m`, 0.3 m high), which stands on the
stone ground floor (wall_stone_*, 4 m) set back 0.4 m: the joists' ends show under the beam on the street side."""

import math

FAMILY = "timber"
BUDGET = "big"
VARIANTS = {
    "upper_4m": {"kind": "upper", "length": 4.0, "window": False},
    "upper_window": {"kind": "upper", "length": 4.0, "window": True},
    "jetty_4m": {"kind": "jetty", "length": 4.0, "window": False},
    # Boarded between the timbers instead of plastered (the concept's darker houses): oak boards, upright.
    "upper_boards_4m": {"kind": "upper", "length": 4.0, "window": False, "infill": "wood"},
    "upper_boards_window": {"kind": "upper", "length": 4.0, "window": True, "infill": "wood"},
}

HEIGHT = 3.0               # an upper storey
THICK = 0.3
TIMBER = 0.18              # posts and rails, face width
PROUD = 0.03               # how far the timbers stand out of the plaster on each face
WINDOW = (0.9, 1.0, 0.85)  # width, height, sill height above the storey's floor
JETTY = (0.3, 0.4)         # the jetty's height, how far it reaches out over the storey below
JOIST = (0.14, 0.16)       # a joist end's width and height
JOIST_SPACING = 0.5


def build(prop, kind, length, window, infill="plaster_old"):
    half = length / 2
    if kind == "jetty":
        height, reach = JETTY
        # The bressumer along the front, under the upper storey's sole; the joists' ends under it, from just in front of
        # it back into the ground floor's wall (which stands `reach` further back, towards +Z: the street is -Z).
        beam_h = height - JOIST[1]
        prop.box((0, JOIST[1] + beam_h / 2, 0), (length, beam_h, THICK + 2 * PROUD), "wood_dark", grain="x", lods=(0, 1, 2),
                 name="bressumer")
        front, back = -THICK / 2 - 0.04, reach - THICK / 2 + 0.05
        prop.box((0, JOIST[1] / 2, (front + back) / 2), (length, JOIST[1], back - front), "wood_dark", grain="x",
                 lods=(1, 2), name="joists")  # the joists' ends as one slab from afar
        count = int(length / JOIST_SPACING)
        for n in range(count):
            x = -half + JOIST_SPACING / 2 + n * JOIST_SPACING
            prop.box((x, JOIST[1] / 2, (front + back) / 2), (JOIST[0], JOIST[1], back - front), "wood_dark", grain="z",
                     lods=(0,), name="joist")
        prop.collide((0, height / 2, (front + back) / 2), (half, height / 2, (back - front) / 2))
        return

    # The plaster infill, as boxes around the window like the kit's walls; the timbers stand proud of it on both faces.
    pieces = []
    if window:
        w, h, sill = WINDOW
        pieces += [(-half, -w / 2, 0.0, HEIGHT), (w / 2, half, 0.0, HEIGHT), (-w / 2, w / 2, sill + h, HEIGHT),
                   (-w / 2, w / 2, 0.0, sill)]
    else:
        pieces.append((-half, half, 0.0, HEIGHT))
    for x0, x1, y0, y1 in pieces:
        prop.box(((x0 + x1) / 2, (y0 + y1) / 2, 0), (x1 - x0, y1 - y0, THICK), infill, grain="y", aligned=True,
                 lods=(0, 1) if window else (0, 1, 2), name="infill")
    if window:
        # Far away: one slab, the dark glass laid on its street face.
        prop.box((0, HEIGHT / 2, 0), (length, HEIGHT, THICK), infill, grain="y", aligned=True, lods=(2,), name="infill")
        w, h, sill = WINDOW
        prop.box((0, sill + h / 2, -THICK / 2 - 0.005), (w, h, 0.01), "glass", lods=(2,), name="glass")

    depth = THICK + 2 * PROUD

    def timber(centre, size, rotate=(0, 0, 0), lods=(0, 1), name="timber", grain=None):
        prop.box(centre, (size[0], size[1], depth), "wood_dark", rotate=rotate, grain=grain, lods=lods, name=name)

    # Sole plate, head plate, posts at the ends and every metre, a middle rail.
    timber((0, TIMBER / 2, 0), (length, TIMBER), lods=(0, 1) if window else (0, 1, 2), name="sole", grain="x")
    timber((0, HEIGHT - TIMBER / 2, 0), (length, TIMBER), lods=(0, 1) if window else (0, 1, 2), name="head", grain="x")
    posts = [-half + TIMBER / 2, half - TIMBER / 2]
    if window:
        w = WINDOW[0]
        posts += [-w / 2 - TIMBER / 2, w / 2 + TIMBER / 2]
    else:
        posts += [-half / 2, 0.0, half / 2]
    for x in posts:
        outer = abs(x) > half - TIMBER
        timber((x, HEIGHT / 2, 0), (TIMBER, HEIGHT - 2 * TIMBER), lods=((0, 1) if window else (0, 1, 2)) if outer else
               ((0,) if window else (0, 1)), name="post", grain="y")
    rail_y = 1.35
    spans = [(-half + TIMBER, posts[2] - TIMBER / 2), (posts[3] + TIMBER / 2, half - TIMBER)] if window else \
        [(-half + TIMBER, half - TIMBER)]
    for x0, x1 in spans:
        timber(((x0 + x1) / 2, rail_y, 0), (x1 - x0, TIMBER * 0.8), lods=(0,) if window else (0, 1), name="rail", grain="x")
    # Braces from the outer posts' feet up to the rail, leaning in: the frame's diagonals.
    for sign in (-1, 1):
        x_foot = sign * (half - TIMBER)
        x_top = sign * (half - TIMBER - 0.9)
        y_foot, y_top = TIMBER, rail_y - TIMBER * 0.4
        dx, dy = x_top - x_foot, y_top - y_foot
        angle = math.degrees(math.atan2(dy, dx))
        timber(((x_foot + x_top) / 2, (y_foot + y_top) / 2, 0), (math.hypot(dx, dy), TIMBER * 0.75), rotate=(0, 0, angle),
               lods=(0,), name="brace", grain="x")
    if window:
        w, h, sill = WINDOW
        # Leaded glass, dark (the street's houses sleep; lit windows are the scene's own emissive panes), its frame.
        prop.box((0, sill + h / 2, -THICK / 2 + 0.06), (w, h, 0.02), "glass", lods=(0, 1), name="glass")
        timber((0, sill - 0.04, 0), (w + 0.1, 0.08), lods=(0,), name="sill", grain="x")
        timber((0, sill + h / 2, -0.02), (0.04, h), lods=(0,), name="mullion", grain="y")
        timber((0, sill + h * 0.55, -0.02), (w, 0.04), lods=(0,), name="transom", grain="x")
    for x0, x1, y0, y1 in pieces:
        prop.collide(((x0 + x1) / 2, (y0 + y1) / 2, 0), ((x1 - x0) / 2, (y1 - y0) / 2, THICK / 2))
