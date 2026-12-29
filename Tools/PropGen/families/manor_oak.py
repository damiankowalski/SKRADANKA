"""The manor's ground-floor joinery as modelled wood, not a picture of it: raised oak panels in the dining hall (floor to
cornice) and the drawing room (to the chair rail), the ceilings' single boards over hewn beams and joists, the dining
hall's wide floorboards. The plan is `manor.py`'s, whose shells leave these surfaces out. A panel stands in front of the
wall's face by no more than the skirting does; the level's plain boxes stay the collision."""

from propgen import shape

from . import manor, taproom

FAMILY = "manor_oak"
BUDGET = "hero"
SHARED = True
KIT = ("shape.py", "../families/manor.py", "../families/taproom.py")
PIVOT = "floor"

DROP = 0.26                     # the beams' height under the boards
BEAM_WIDTH = 0.24
PROUD = 0.034                   # how far the panels stand out of the wall
BAY = 0.86                      # a panel's width with its stiles, about
STILE = 0.055                   # half the plain wood between two panels
# A panel's section from its edge in, (inset in metres, share of PROUD): the moulding, the sunk ground (`GROOVE`, the ring drawn
# in dark wood, so every panel has its outline from across the room), the raised field.
SECTION = (((0.0, 0.0), (0.016, 1.0), (0.04, 0.8), (0.058, 0.0), (0.082, 0.0), (0.16, 0.9)), ((0.018, 1.0), (0.058, 0.0), (0.082, 0.0), (0.16, 0.9)))
GROOVE = 0.058
CEILINGS = {"Dining": ("z", 2.0, 0), "Drawing": ("z", 3.0, 0), "Kitchen": ("x", 2.4, 13), "Hall": ("z", 2.0, 0)}  # beams' axis and step, joists
# The panels' rows by room: from, to; the last ends under the cornice or the chair rail.
PANELS = {"Dining": ((0.2, 0.98), (1.12, 2.42), (2.5, 3.42)), "Drawing": ((0.2, 0.98),)}
VARIANTS = {**{f"{name.lower()}_ceiling": {"kind": "ceiling", "name": name} for name in CEILINGS},
            **{f"{name.lower()}_panels": {"kind": "panels", "name": name} for name in PANELS},
            "dining_floor": {"kind": "floor", "name": "Dining"}}


def height(variant):
    """The height a piece's pivot stands at in the room."""
    return manor.CLEAR[0] - DROP if variant.endswith("ceiling") else PANELS[VARIANTS[variant]["name"]][0][0] if variant.endswith("panels") else 0.0


def build(prop, kind, name):
    {"ceiling": ceiling, "panels": panels, "floor": floor}[kind](prop, name)
    prop.collide((0, 0, 0), (0.1, 0.01, 0.1))


def inside(name):
    """A room's inner half sizes; its pivot is its middle."""
    (x0, z0, x1, z1), = manor.GROUND[name]
    return (x1 - x0) / 2 - manor.INNER, (z1 - z0) / 2 - manor.INNER


def floor(prop, name):
    hx, hz = inside(name)
    taproom.boards(prop, hx + 0.02, hz + 0.02, "floor_manor", up=True)
    prop.box((0, -0.03, 0), (2 * hx, 0.01, 2 * hz), "pitch", lods=(0, 1), name="dark")


def ceiling(prop, name):
    """Boards on hewn beams along one axis; the hall's stay clear of the great stairs' well."""
    hx, hz = inside(name)
    axis, step, joists = CEILINGS[name]
    cx, cz = manor.origin(f"room_{name.lower()}")
    parts = [((-hx, -hz, hx, hz))]
    if name == "Hall":
        x0, z0, _, z1 = manor.GRAND_STAIRS
        x0, z0, z1 = x0 - cx, z0 - cz, z1 - cz
        parts = [(-hx, -hz, x0, hz), (x0, -hz, hx, z0), (x0, z1, hx, hz)]
    for a, b, c, d in parts:
        taproom.boards(prop, (c - a) / 2, (d - b) / 2, "beam_oak", up=False, at=((a + c) / 2, DROP, (b + d) / 2))
    across, along = (hx, hz) if axis == "z" else (hz, hx)
    count = max(1, round(2 * across / step))
    for k in range(1, count):
        s, low, high = -across + 2 * across * k / count, -along - 0.03, along + 0.03
        if name == "Hall" and s + cx > manor.GRAND_STAIRS[0] - 0.2:
            high = manor.GRAND_STAIRS[1] - cz - 0.02
        for lods, pieces, chamfer, wobble in (((0,), 9, 0.03, 0.009), ((1,), 3, 0.03, 0.0), ((2,), 1, 0.0, 0.0)):
            ends = [(s, DROP / 2, l) if axis == "z" else (l, DROP / 2, s) for l in (low, high)]
            taproom.timber(prop, *ends, BEAM_WIDTH, DROP - 2 * wobble, lods, pieces, chamfer, wobble, name="beam")
    for k in range(joists):
        s = -along + 0.3 + (2 * along - 0.6) * k / (joists - 1)
        ends = [(l, DROP - 0.06, s) if axis == "z" else (s, DROP - 0.06, l) for l in (-across, across)]
        for lods, pieces, chamfer in (((0,), 3, 0.014), ((1,), 1, 0.0)):
            taproom.timber(prop, *ends, 0.1, 0.12, lods, pieces, chamfer, 0.004 if chamfer else 0.0, name="joist")


def panels(prop, name):
    shell = manor.Shell(prop, manor.origin(f"room_{name.lower()}"))
    base = PANELS[name][0][0]
    w, h, sill = manor.WINDOW
    targets = [(shape.part(prop, "panel_field", (lod,), "panels"), shape.part(prop, "wood_ebony", (lod,), "grooves") if lod < 2 else None) for lod in range(3)]
    metres = prop.materials["panel_field"]["metres_per_repeat"]
    for axis, line, facing, a, b in manor.runs(manor.GROUND[name]):
        at = line + facing * manor.INNER
        blocked = [(s - wide / 2 - 0.14, s + wide / 2 + 0.14, 0.0, top + 0.14) for s, wide, top in manor.holes_on(axis, line, manor.GROUND_OPENINGS) if a < s < b]
        side = manor.side_of(axis, line)
        blocked += [(s - w / 2 - 0.17, s + w / 2 + 0.17, sill - 0.1, sill + h + 0.15) for s in (manor.WINDOWS[side][0] if side else ()) if a < s < b]
        cuts = sorted({a, b} | {c for low, high, *_ in blocked for c in (low, high)})
        for s0, s1 in zip(cuts, cuts[1:]):
            wall = [hole for hole in blocked if hole[0] < (s0 + s1) / 2 < hole[1]]
            count = max(1, round((s1 - s0) / BAY))
            wide = (s1 - s0) / count
            if wide < 0.32:
                continue
            for low, high in PANELS[name]:
                spans = [(low, high)]
                for *_, y0, y1 in wall:
                    spans = [(max(p, lo), min(q, hi)) for p, q in spans for lo, hi in ((0.0, y0), (y1, 9.0)) if min(q, hi) - max(p, lo) > 0.3]
                for y0, y1 in spans:
                    for k in range(count):
                        panel(prop, shell, targets, metres, axis, at, facing, s0 + k * wide + STILE, s0 + (k + 1) * wide - STILE, y0 - base, y1 - base)


def panel(prop, shell, targets, metres, axis, at, facing, a, b, y0, y1):
    """One raised panel: rings of its section, then the flat field; the grain runs up, one board of the sheet a panel."""
    board, start = prop.random.randrange(8), prop.random.uniform(0, 4)

    def ring(inset, proud):
        c = at + facing * (0.001 + PROUD * proud)
        out = []
        for s, y in ((a + inset, y0 + inset), (b - inset, y0 + inset), (b - inset, y1 - inset), (a + inset, y1 - inset)):
            point = (c, y, s) if axis == "x" else (s, y, c)
            out.append(((point[0] - shell.at[0], point[1], point[2] - shell.at[1]), ((board + 0.06 + 0.88 * (s - a) / (b - a)) / 8, (start - y) / metres)))
        return out

    front = (facing, 0, 0) if axis == "x" else (0, 0, facing)
    for lod, section in enumerate(SECTION + (((0.03, 0.4),),)):
        oak, dark = targets[lod]
        rings = [ring(*step) for step in section]
        for outer, inner, (i0, p0), (i1, p1) in zip(rings, rings[1:], section, section[1:]):
            run, climb = i1 - i0, (p1 - p0) * PROUD
            for k, (ds, dy) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):  # below, right, above, left: outwards
                m = (k + 1) % 4
                tilt = (0.0, dy * climb, ds * climb) if axis == "x" else (ds * climb, dy * climb, 0.0)
                normal = tuple(front[i] * run + tilt[i] for i in range(3))
                four = [outer[k], outer[m], inner[m], inner[k]]
                shape.face(dark if i0 == GROOVE else oak, [p for p, _ in four], shape.normalize(normal), [uv for _, uv in four])
        shape.face(oak, [p for p, _ in rings[-1]], front, [uv for _, uv in rings[-1]])
