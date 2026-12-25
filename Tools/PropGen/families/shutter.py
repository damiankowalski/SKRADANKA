"""Window shutters for the street's houses: a pair of ledged board leaves, folded back flat against the wall beside a
window or closed over it, and a pair whose leaf has lost its lower hinge and hangs askew. Sizes follow the openings
they serve: the stone ground floor's window (wall.py WINDOW, 0.8 m) and the timber upper storey's (timber.py, 0.9 m),
both 1 m tall; the manor's are its tall windows' (manor.py). The pivot is the middle of the window's sill line on the wall's face, the leaves' front towards -Z (the
lane); the scene sets the prop just proud of the wall. A closed leaf shows its boards and iron straps to the lane, an
open one its ledges and brace (the straps lie against the wall)."""

import math

FAMILY = "shutter"
BUDGET = "clutter"
VARIANTS = {
    "ground_open": {"width": 0.8, "closed": False},
    "ground_closed": {"width": 0.8, "closed": True},
    "upper_open": {"width": 0.9, "closed": False},
    "upper_closed": {"width": 0.9, "closed": True},
    "upper_hanging": {"width": 0.9, "closed": False, "hanging": 9.0},
    "manor_open": {"width": 1.1, "closed": False, "height": 1.6},  # the manor's windows (manor.py WINDOW)
    "manor_closed": {"width": 1.1, "closed": True, "height": 1.6},
}

HEIGHT = 1.0
BOARD = 0.025       # the boards' thickness
LEDGE = (0.09, 0.02)  # a ledge's (batten's) height, thickness
BOARDS = 3          # boards per leaf
GAP = 0.04          # an open leaf's hinge edge from the opening's side (the wall's frame between)


def leaf(prop, x0, x1, closed, tilt=0.0, hinge=None, lift=0.0, height=HEIGHT):
    """One leaf from x0 to x1 (x0 the hinge edge), `height` tall from y = 0. `closed`: the boards and straps face the
    lane (-Z), else the ledges do. `tilt`: degrees turned in the wall's plane about `hinge` (x, y). Returns the leaf's
    corners for its collision box."""
    width = abs(x1 - x0)
    sign = 1 if x1 > x0 else -1
    face = -1 if closed else 1            # which side of the leaf the boards are on (-1: the lane's)
    depth = BOARD + LEDGE[1]               # boards and ledges together, centred on the pivot's plane
    board_z = face * (depth - BOARD) / 2
    ledge_z = -face * (depth - LEDGE[1]) / 2
    hx, hy = hinge if hinge else (x0, height)
    angle = math.radians(tilt)

    def at(x, y):
        """A point of the untilted leaf, turned about the hinge and lifted."""
        dx, dy = x - hx, y - hy
        return (hx + dx * math.cos(angle) - dy * math.sin(angle), hy + dx * math.sin(angle) + dy * math.cos(angle) + lift)

    def part(x, y, z, size, material, lods, name, grain, rotate=0.0, board=False):
        px, py = at(x, y)
        prop.box((px, py, z), size, material, rotate=(0, 0, tilt + rotate), grain=grain, board=board, lods=lods, name=name)

    # The boards, upright, a hair apart; one slab from afar.
    step = width / BOARDS
    for n in range(BOARDS):
        x = x0 + sign * step * (n + 0.5)
        part(x, height / 2, board_z, (step - 0.006, height, BOARD), "wood_dark", (0,), "board", "y", board=True)
    part((x0 + x1) / 2, height / 2, board_z, (width, height, BOARD), "wood_dark", (1, 2), "leaf", "y")
    # Two ledges across the back and a brace between them, rising from the hinge's foot.
    inner = width - 0.04
    for y in (0.18, height - 0.18):
        part((x0 + x1) / 2, y, ledge_z, (inner, LEDGE[0], LEDGE[1]), "wood", (0, 1), "ledge", "x")
    rise = height - 0.36 - LEDGE[0]
    run = inner - 0.08
    brace = math.degrees(math.atan2(rise, run)) * sign
    part((x0 + x1) / 2, height / 2, ledge_z, (math.hypot(rise, run), LEDGE[0] * 0.8, LEDGE[1]), "wood", (0,), "brace", "x",
         rotate=brace)
    # Strap hinges on the boards' face over the ledges, ending in a knuckle at the hinge edge.
    strap_z = board_z + face * (BOARD / 2 + 0.002)
    for y in (0.18, height - 0.18):
        part(x0 + sign * width * 0.33, y, strap_z, (width * 0.62, 0.035, 0.004), "iron", (0,), "strap", "x")
        part(x0, y, 0.0, (0.02, 0.07, 0.03), "iron", (0,), "knuckle", "y")
    return [at(x, y) for x in (x0, x1) for y in (0.0, height)]


def build(prop, width, closed, hanging=0.0, height=HEIGHT):
    if closed:
        # Two leaves meeting in the middle of the opening, overlapping its frame by 4 cm a side.
        half = width / 2 + 0.04
        leaf(prop, -half, 0.0, True, height=height)
        leaf(prop, half, 0.0, True, height=height)
        prop.collide((0, height / 2, 0), (half, height / 2, 0.03))
        return
    hinge = width / 2 + GAP
    span = width / 2 + 0.04
    # The hanging leaf turns about its top hinge, its outer edge down: lift the whole pair so its lowest corner is the
    # base (the scene finds the sill line from the prop's height, BuildDemoProject.py).
    lift = 0.0
    if hanging:
        a, top = math.radians(hanging), height - 0.18
        lift = max(0.0, span * math.sin(a) + top * math.cos(a) - top)  # the outer foot's drop
    left = leaf(prop, -hinge, -hinge - span, False, lift=lift, height=height)
    right = leaf(prop, hinge, hinge + span, False, tilt=-hanging, hinge=(hinge, height - 0.18), lift=lift, height=height)
    for corners in (left, right):
        xs, ys = [c[0] for c in corners], [c[1] for c in corners]
        prop.collide(((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, 0),
                     ((max(xs) - min(xs)) / 2, (max(ys) - min(ys)) / 2, 0.03))
