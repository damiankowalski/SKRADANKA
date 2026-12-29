"""The mayor's manor over the first mission's plan: every room as one continuous shell (walls with their openings, floor,
ceiling, beams, mouldings), every front of the house, the roof and both staircases, so that panelling, stones and floor
boards run on past doors and windows.

Drawn only: what bodies, lamps' shadow rays and guards' eyes meet are the plain boxes of the level (`floor_plan` in
Tools/BuildDemoProject.py, built from the same tables below), whose faces lie where these walls are (`INNER` off the
plan's lines). The plan's coordinates are the level's (metres, a storey's floor at 0); a piece's pivot is
`origin(variant)` there."""

import math

from propgen import shape

FAMILY = "manor"
BUDGET = "hero"
KIT = ("shape.py",)
WALL = 0.3
INNER = WALL / 2
STOREY = 4.0
CLEAR = (3.7, 4.0)      # each storey's height from its floor to its ceiling
LEAF = 2.22             # a door leaf's height: above it a doorway is closed by a panel up to its top

# Rooms as rectangles (x0, z0, x1, z1) and the ways through the walls (x, z, width, top).
GROUND = {"Dining": [(50, -10, 62, 0)], "Drawing": [(62, -10, 80, 0)], "Kitchen": [(50, 0, 58, 10)],
          "BackStairs": [(58, 0, 62, 10)], "Hall": [(62, 0, 74, 10)], "Bath": [(74, 0, 80, 5)], "Cloak": [(74, 5, 80, 10)]}
GROUND_OPENINGS = [(50, -5, 1.4, 2.4), (54, 10, 1.4, 2.4), (66, 10, 2.4, 3.0), (54, 0, 1.4, 2.4), (58, 9.1, 1.4, 2.4),
                   (62, -5, 2.4, 3.0), (66, 0, 2.4, 3.0), (74, 2.5, 1.4, 2.4), (74, 9.2, 1.4, 2.4)]
UPPER = {"Library": [(50, -10, 64, 0)], "Bedroom": [(64, -10, 80, 0)],
         "Corridor": [(50, 0, 80, 3), (58, 3, 62, 10), (70, 3, 74, 10)],
         "MaidRoom": [(50, 3, 58, 10)], "Guest": [(62, 3, 70, 10)], "UpperBath": [(74, 3, 80, 10)]}
UPPER_OPENINGS = [(57, 0, 1.4, 2.4), (72, 0, 1.4, 2.4), (64, -2, 1.4, 2.4), (54, 3, 1.4, 2.4), (66, 3, 1.4, 2.4), (77, 3, 1.4, 2.4)]
BACK_STAIRS, GRAND_STAIRS = (58.15, 3.0, 61.85, 8.4), (70.15, 3.0, 73.85, 8.4)
STEPS = 25              # both flights rise to the north, treads of equal height
HOUSE = (50, -10, 80, 10)

# The windows: along each front, by storey; `LIT` glow. The rooms of the ground floor show them from inside too.
WINDOW = (1.1, 1.6, 1.0)  # width, height, sill
WINDOWS = {"south": ((57, 60, 63, 69, 72, 75, 78), (51.5, 54, 57, 60, 63, 66, 69, 72, 75, 78)),
           "north": ((53, 59, 65, 68, 75, 78), (53, 56, 59, 62, 65, 68, 71.5, 75, 78)),
           "west": ((-7.6, -2.4, 8.4), (-7.5, -2.5, 2.5, 7.5)),
           "east": ((-7.5, -1.5, 2.5, 7.5), (-7.5, -2.5, 2.5, 7.5))}
LIT = {("north", 1, 53), ("north", 0, 59), ("north", 1, 68), ("north", 0, 75), ("west", 1, -7.5), ("west", 1, -2.5),
       ("south", 0, 57), ("south", 0, 63), ("south", 0, 69), ("south", 1, 54), ("south", 1, 78)}
SIDES = {"south": ("z", 10, 1), "north": ("z", -10, -1), "west": ("x", 50, -1), "east": ("x", 80, 1)}  # axis, line, outwards

# The first floor's windows that its rooms show from inside (side, along): the others stand behind the library's cases, the
# beds and the wardrobe.
UPPER_GLAZED = {("west", -7.5), ("west", -2.5), ("north", 53),
                ("north", 65), ("north", 68), ("north", 71.5), ("north", 78), ("east", -7.5),
                ("west", 7.5), ("south", 54), ("south", 57), ("south", 63), ("south", 69), ("south", 75), ("south", 78), ("east", 7.5)}

# wall, floor, ceiling, trim: materials; dado: a rail at that height; beams: every so many metres, along an axis.
# wainscot: another material from the floor up to the dado, whose rail covers the join.
STYLES = {
    "Dining": {"wall": "panel_ground", "floor": "wood", "trim": "wood_ebony", "dado": 1.03, "beams": ("z", 2.0)},
    "Drawing": {"wall": "wallpaper", "wainscot": "panel_ground", "dado": 1.05, "floor": "carpet_red", "trim": "wood_ebony", "beams": ("z", 3.0)},
    "Kitchen": {"wall": "kitchen_stone", "floor": "tiles", "trim": "wood_dark", "beams": ("x", 1.6)},
    "BackStairs": {"wall": "plaster_manor", "floor": "tiles", "trim": "wood_dark"},
    "Hall": {"wall": "hall_stone", "floor": "flags_hall", "trim": "wood_ebony", "beams": ("z", 2.0)},
    "Bath": {"wall": "plaster_manor", "wainscot": "tiles_blue", "floor": "tiles_blue", "trim": "wood_dark", "dado": 1.4},
    "Cloak": {"wall": "plaster_manor", "floor": "flags_hall", "trim": "wood_dark"},
    "Library": {"wall": "panel_library", "floor": "boards_waxed", "trim": "wood_ebony", "beams": ("z", 2.0)},
    "Corridor": {"wall": "wallpaper_ochre", "wainscot": "panel_library", "floor": "boards_waxed", "trim": "wood_ebony", "dado": 1.02},
    "Bedroom": {"wall": "wallpaper_green", "wainscot": "panel_library", "floor": "boards_waxed", "trim": "wood_ebony", "dado": 1.02, "beams": ("z", 2.0)},
    "MaidRoom": {"wall": "whitewash", "floor": "wood", "trim": "wood_dark", "beams": ("z", 1.6)},
    "Guest": {"wall": "wallpaper", "floor": "boards_waxed", "trim": "wood_ebony", "dado": 0.9},
    "UpperBath": {"wall": "whitewash", "wainscot": "tiles_blue", "floor": "tiles_blue", "trim": "wood_dark", "dado": 1.4},
}
# Ground-floor surfaces modelled on their own: the walls in relief stone (manor_stone), the ceilings and the dining hall's floor
# in single boards (manor_oak); the shells leave them out.
RELIEF, BOARDED = ("Hall", "Kitchen"), {"Dining": ("ceiling", "floor"), "Drawing": ("ceiling",), "Kitchen": ("ceiling",), "Hall": ("ceiling",)}
PLAIN = {"wall": "whitewash", "floor": "wood_dark", "trim": "wood_dark"}

VARIANTS = {**{f"room_{name.lower()}": {"part": "room", "name": name, "storey": 0} for name in GROUND},
            **{f"room_{name.lower()}": {"part": "room", "name": name, "storey": 1} for name in UPPER},
            **{f"front_{side}": {"part": "front", "name": side} for side in SIDES},
            "roof": {"part": "roof", "name": "roof"},
            "stairs_grand": {"part": "stairs", "name": "grand"}, "stairs_back": {"part": "stairs", "name": "back"}}

FLOOR = 0.006           # the drawn floor, a hair over the level's own
OUT = 0.24              # a front's pivot, off the plan's line
REVEAL = 0.1            # how deep a window's glass lies in the wall
QUOIN, PLINTH, BAND, CORNICE = 0.45, 0.7, (3.85, 4.1), (7.75, 8.1)


def origin(variant):
    """Where a piece's pivot lies on the plan (x, z)."""
    spec = VARIANTS[variant]
    if spec["part"] == "room":
        rects = (UPPER if spec["storey"] else GROUND)[spec["name"]]
        return (min(r[0] for r in rects) + max(r[2] for r in rects)) / 2, (min(r[1] for r in rects) + max(r[3] for r in rects)) / 2
    if spec["part"] == "front":
        axis, line, out = SIDES[spec["name"]]
        across, along = line + out * OUT, 65.0 if axis == "z" else 0.0
        return (across, along) if axis == "x" else (along, across)
    if spec["part"] == "stairs":
        x0, z0, x1, z1 = GRAND_STAIRS if spec["name"] == "grand" else BACK_STAIRS
        return (x0 + x1) / 2, (z0 + z1) / 2
    return 65.0, 0.0


def holes_on(axis, line, openings):
    """The doorways in a wall: (centre, width, top)."""
    return [((oz, width, top) if axis == "x" else (ox, width, top)) for ox, oz, width, top in openings
            if abs((ox if axis == "x" else oz) - line) < 1e-6]


class Shell:
    """Builds in the plan's coordinates; moves everything to the piece's pivot."""

    def __init__(self, prop, at):
        self.prop, self.at = prop, at

    def face(self, material, lods, points, normal, uv, name="face"):
        metres = self.prop.materials[material].get("metres_per_repeat", 1.0)
        shape.face(shape.part(self.prop, material, lods, name), [(x - self.at[0], y, z - self.at[1]) for x, y, z in points],
                   normal, [(u / metres, v / metres) for u, v in uv])

    def box(self, material, lods, low, high, grain=None, name="box", board=False):
        size = tuple(b - a for a, b in zip(low, high))
        if min(size) < 1e-4:
            return
        self.prop.box(((low[0] + high[0]) / 2 - self.at[0], (low[1] + high[1]) / 2, (low[2] + high[2]) / 2 - self.at[1]), size,
                      material, grain=grain, lods=lods, name=name, board=board)

    def bar(self, material, lods, axis, line, side, a, b, y0, y1, depth, name="moulding"):
        """A board on a wall's face: along the wall from a to b, y0 to y1, standing `depth` out towards `side`."""
        c0, c1 = sorted((line, line + side * depth))
        grain = "y" if y1 - y0 > b - a else ("z" if axis == "x" else "x")
        if axis == "x":
            self.box(material, lods, (c0, y0, a), (c1, y1, b), grain, name)
        else:
            self.box(material, lods, (a, y0, c0), (b, y1, c1), grain, name)

    def upright(self, material, lods, axis, line, facing, a, b, y0, y1, name="wall"):
        """A flat piece of wall; V runs down, so what has a top has it up."""
        if b - a < 1e-6 or y1 - y0 < 1e-6:
            return
        corners = [(a, y0), (b, y0), (b, y1), (a, y1)]
        self.face(material, lods, [(line, y, s) if axis == "x" else (s, y, line) for s, y in corners],
                  (facing, 0, 0) if axis == "x" else (0, 0, facing), [(s, -y) for s, y in corners], name)

    def pierced(self, material, lods, axis, line, facing, a, b, y0, y1, holes):
        """A wall with rectangular holes (s0, s1, low, high)."""
        cuts = sorted({a, b} | {min(b, max(a, s)) for h in holes for s in h[:2]})
        for s0, s1 in zip(cuts, cuts[1:]):
            y = y0
            for h in sorted((h for h in holes if h[0] < (s0 + s1) / 2 < h[1]), key=lambda h: h[2]):
                self.upright(material, lods, axis, line, facing, s0, s1, y, h[2])
                y = h[3]
            self.upright(material, lods, axis, line, facing, s0, s1, y, y1)

    def level(self, material, lods, rect, y, up, holes=(), name="floor", turn=False):
        """A floor or a ceiling over a rectangle, open over `holes` (rectangles)."""
        x0, z0, x1, z1 = rect
        cuts = sorted({x0, x1} | {min(x1, max(x0, c)) for h in holes for c in (h[0], h[2])})
        for a, b in zip(cuts, cuts[1:]):
            z = z0
            spans = sorted((max(z0, h[1]), min(z1, h[3])) for h in holes if h[0] < (a + b) / 2 < h[2] and h[1] < z1 and h[3] > z0)
            for low, high in spans + [(z1, z1)]:
                if low - z > 1e-6 and b - a > 1e-6:
                    points = [(a, y, z), (b, y, z), (b, y, low), (a, y, low)]
                    self.face(material, lods, points, (0, 1 if up else -1, 0),
                              [(p[2], p[0]) if turn else (p[0], p[2]) for p in points], name)
                z = max(z, high)

    def reveal(self, material, lods, axis, line, inward, s0, s1, y0, y1, depth, sill=False):
        """The sides, the head and (a window's) the sill of an opening, from the wall's face `depth` into the wall."""
        back = line + inward * depth
        for s, facing in ((s0, 1), (s1, -1)):
            points = [(line, y0), (back, y0), (back, y1), (line, y1)]
            self.face(material, lods, [(c, y, s) if axis == "x" else (s, y, c) for c, y in points],
                      (0, 0, facing) if axis == "x" else (facing, 0, 0), points, "jamb")
        for y, facing in ((y1, -1),) + (((y0, 1),) if sill else ()):
            points = [(line, s0), (back, s0), (back, s1), (line, s1)]
            self.face(material, lods, [(c, y, s) if axis == "x" else (s, y, c) for c, s in points], (0, facing, 0), points, "head")

    def surround(self, material, lods, axis, line, side, s0, s1, y0, y1, width, depth, foot=False):
        """A frame of boards or stones round an opening."""
        for a, b in ((s0 - width, s0), (s1, s1 + width)):
            self.bar(material, lods, axis, line, side, a, b, y0, y1, depth, "frame")
        self.bar(material, lods, axis, line, side, s0 - width, s1 + width, y1, y1 + width, depth * 1.15, "frame")
        if foot:
            self.bar(material, lods, axis, line, side, s0 - width - 0.03, s1 + width + 0.03, y0 - 0.07, y0, depth * 1.8, "sill")

    def window(self, axis, line, side, centre, base, frame, lit, lod, glass="glass"):
        """A leaded window set into the wall's face at `line`, seen from `side`."""
        w, h, sill = WINDOW
        s0, s1, y0, y1 = centre - w / 2, centre + w / 2, base + sill, base + sill + h
        lods = (lod,)
        back = line - side * REVEAL
        self.upright("glass_lit" if lit else glass, lods, axis, back, side, s0, s1, y0, y1, "glass")
        self.reveal(frame, lods, axis, line, -side, s0, s1, y0, y1, REVEAL, sill=True)
        if lod == 2:
            return
        self.surround(frame, lods, axis, line, side, s0, s1, y0, y1, 0.13, 0.045, foot=True)
        lead = "wood_ebony"
        self.bar(lead, lods, axis, back, side, centre - 0.03, centre + 0.03, y0, y1, 0.05, "mullion")
        self.bar(lead, lods, axis, back, side, s0, s1, y0 + h * 0.66, y0 + h * 0.66 + 0.05, 0.05, "transom")
        if lod == 0:
            for a, b in ((s0, centre - 0.03), (centre + 0.03, s1)):  # the panes' leads
                self.bar("iron", lods, axis, back, side, (a + b) / 2 - 0.007, (a + b) / 2 + 0.007, y0, y1, 0.015, "lead")
                for k in range(1, 6):
                    y = y0 + h * k / 6
                    self.bar("iron", lods, axis, back, side, a, b, y - 0.007, y + 0.007, 0.015, "lead")


def spans(a, b, cuts):
    """[a, b] without the cut intervals."""
    out, at = [], a
    for low, high in sorted(cuts):
        if low > at:
            out.append((at, min(low, b)))
        at = max(at, high)
    if at < b:
        out.append((at, b))
    return [(low, high) for low, high in out if high - low > 1e-3]


def runs(rects):
    """The walls of a room of several rectangles, seen from inside: (axis, line, facing, from, to), their faces' ends
    where the walls beside them have their faces."""
    def inside(x, z):
        return any(r[0] < x < r[2] and r[1] < z < r[3] for r in rects)

    out = []
    for x0, z0, x1, z1 in rects:
        for axis, line, facing, a, b in (("x", x0, 1, z0, z1), ("x", x1, -1, z0, z1), ("z", z0, 1, x0, x1), ("z", z1, -1, x0, x1)):
            def probe(s, across):
                return inside(line + across, s) if axis == "x" else inside(s, line + across)

            others = [((r[1], r[3]) if axis == "x" else (r[0], r[2])) for r in rects]
            cuts = [(low, high) for low, high in others if probe((max(low, a) + min(high, b)) / 2, -facing * 0.5) and min(high, b) > max(low, a)]
            for low, high in spans(a, b, cuts):
                # Where the room goes on past the end the wall turns away: its face reaches round the corner.
                start = low - INNER if probe(low - 0.5, facing * 0.5) else low + INNER
                end = high + INNER if probe(high + 0.5, facing * 0.5) else high - INNER
                out.append((axis, line, facing, start, end))
    return out


def side_of(axis, line):
    return next((name for name, (a, at, _) in SIDES.items() if a == axis and at == line), None)


def room(shell, name, storey, lod):
    lods = (lod,)
    rects, openings = (UPPER, UPPER_OPENINGS) if storey else (GROUND, GROUND_OPENINGS)
    rects = rects[name]
    style, height = STYLES.get(name, PLAIN), CLEAR[storey]
    trim = style["trim"]
    for axis, line, facing, a, b in runs(rects):
        at = line + facing * INNER
        holes = [(s - w / 2, s + w / 2, 0.0, top) for s, w, top in holes_on(axis, line, openings) if a < s < b]
        front = side_of(axis, line)
        glazed = [s for s in WINDOWS[front][storey] if a < s < b and (not storey or (front, s) in UPPER_GLAZED)] if front else []
        panes = [(s - WINDOW[0] / 2, s + WINDOW[0] / 2, WINDOW[2], WINDOW[2] + WINDOW[1]) for s in glazed]
        foot = style["dado"] if style.get("wainscot") else 0.0
        if foot:
            shell.pierced(style["wainscot"], lods, axis, at, facing, a, b, 0.0, foot, holes + panes)
        if name not in RELIEF:
            shell.pierced(style["wall"], lods, axis, at, facing, a, b, foot, height, holes + panes)
        for s in glazed:
            shell.window(axis, at, facing, s, 0.0, trim, False, lod)
        for s0, s1, _, top in holes:
            shell.reveal(trim, lods, axis, at, -facing, s0, s1, 0.0, top, INNER)
            shell.bar(trim, lods, axis, line + facing * 0.045, facing, s0, s1, LEAF, top, 0.03, "over the leaf")
            points = [(at, s0), (line, s0), (line, s1), (at, s1)]
            shell.face(style["floor"], lods, [(c, FLOOR, s) if axis == "x" else (s, FLOOR, c) for c, s in points], (0, 1, 0),
                       [((c, s) if axis == "x" else (s, c)) for c, s in points], "threshold")
            if lod < 2:
                shell.surround(trim, lods, axis, at, facing, s0, s1, 0.0, top, 0.12, 0.035)
        if lod == 2:
            continue
        doors = [(s0 - 0.12, s1 + 0.12) for s0, s1, *_ in holes]
        for low, high in spans(a, b, doors):
            shell.bar(trim, lods, axis, at, facing, low, high, 0.0, 0.16, 0.025, "skirting")
            if lod == 0:
                shell.bar(trim, lods, axis, at, facing, low, high, 0.16, 0.185, 0.014, "skirting")
        if style.get("dado"):
            y = style["dado"]
            for low, high in spans(a, b, doors + [(s0 - 0.16, s1 + 0.16) for s0, s1, *_ in panes]):
                shell.bar(trim, lods, axis, at, facing, low, high, y, y + 0.07, 0.03, "dado")
                if lod == 0:
                    shell.bar(trim, lods, axis, at, facing, low, high, y - 0.04, y, 0.015, "dado")
        for y0, y1, depth in ((height - 0.1, height, 0.12), (height - 0.2, height - 0.1, 0.06), (height - 0.24, height - 0.2, 0.025))[:3 - 2 * lod]:
            shell.bar(trim, lods, axis, at, facing, a, b, y0, y1, depth, "cornice")
    wells = (BACK_STAIRS, GRAND_STAIRS)
    for x0, z0, x1, z1 in rects:
        def edge(value, outwards, axis):
            """The wall's face, or the plan's line where the room goes on."""
            x, z = ((value + outwards * 0.5, (z0 + z1) / 2) if axis == "x" else ((x0 + x1) / 2, value + outwards * 0.5))
            return value if any(r[0] < x < r[2] and r[1] < z < r[3] for r in rects) else value - outwards * INNER

        inner = (edge(x0, -1, "x"), edge(z0, -1, "z"), edge(x1, 1, "x"), edge(z1, 1, "z"))
        if "floor" not in BOARDED.get(name, ()):
            shell.level(style["floor"], lods, inner, FLOOR, True, wells if storey else ())
        if "ceiling" in BOARDED.get(name, ()):
            continue
        shell.level("wood_dark", lods, inner, height, False, () if storey else wells, "ceiling", turn=style.get("beams", ("x",))[0] == "x")
        if style.get("beams") and lod < 2:
            axis, step = style["beams"]
            low, high = (inner[0], inner[2]) if axis == "z" else (inner[1], inner[3])
            count = max(1, round((high - low) / step))
            for k in range(1, count):
                c = low + (high - low) * k / count
                span = (inner[1], inner[3]) if axis == "z" else (inner[0], inner[2])
                if name == "Hall" and c > GRAND_STAIRS[0] - 0.2:
                    span = (inner[1], GRAND_STAIRS[1] - 0.02)  # the stairwell stays open
                box = ((c - 0.1, height - 0.24, span[0]), (c + 0.1, height, span[1]))
                if axis == "x":
                    box = tuple((s, y, c) for c, y, s in box)
                shell.box("wood_dark", lods, *box, grain=axis, name="beam")


def front(shell, side, lod):
    lods = (lod,)
    axis, line, out = SIDES[side]
    at = line + out * INNER
    a, b = (HOUSE[0], HOUSE[2]) if axis == "z" else (HOUSE[1], HOUSE[3])
    a, b = a - INNER, b + INNER
    doors = [(s - w / 2, s + w / 2, 0.0, top) for s, w, top in holes_on(axis, line, GROUND_OPENINGS)]
    windows = [(s, storey * STOREY, (side, storey, s) in LIT) for storey in (0, 1) for s in WINDOWS[side][storey]]
    panes = [(s - WINDOW[0] / 2, s + WINDOW[0] / 2, base + WINDOW[2], base + WINDOW[2] + WINDOW[1]) for s, base, _ in windows]
    shell.pierced("render", lods, axis, at, out, a, b, 0.0, 2 * STOREY + 0.1, doors + panes)
    for s, base, lit in windows:
        shell.window(axis, at, out, s, base, "ashlar", lit, lod)
    for s0, s1, _, top in doors:
        shell.reveal("ashlar", lods, axis, at, -out, s0, s1, 0.0, top, INNER)
        shell.bar("wood_dark", lods, axis, line + out * 0.045, out, s0, s1, LEAF, top, 0.03, "over the leaf")
        if lod < 2:
            wide = s1 - s0 > 2
            shell.surround("ashlar", lods, axis, at, out, s0, s1, 0.0, top, 0.3 if wide else 0.2, 0.08)
            if wide:  # the front door: a cornice on brackets over it
                shell.bar("ashlar", lods, axis, at, out, s0 - 0.55, s1 + 0.55, top + 0.42, top + 0.56, 0.3, "canopy")
                shell.bar("ashlar", lods, axis, at, out, s0 - 0.45, s1 + 0.45, top + 0.3, top + 0.42, 0.2, "canopy")
                for c in (s0 - 0.22, s1 + 0.22):
                    shell.bar("ashlar", lods, axis, at, out, c - 0.1, c + 0.1, top - 0.1, top + 0.3, 0.15, "bracket")
        points = [(at, s0), (line, s0), (line, s1), (at, s1)]
        shell.face("flags", lods, [(c, FLOOR, s) if axis == "x" else (s, FLOOR, c) for c, s in points], (0, 1, 0), points, "threshold")
    if lod == 2:
        shell.bar("ashlar", lods, axis, at, out, a, b, *CORNICE, 0.2, "cornice")
        return
    gaps = [(s0 - 0.3 - 0.02 * (s1 - s0 > 2), s1 + 0.3 + 0.02 * (s1 - s0 > 2)) for s0, s1, *_ in doors]
    for low, high in spans(a, b, gaps):
        shell.bar("stone_dark", lods, axis, at, out, low, high, 0.0, PLINTH, 0.05, "plinth")
        shell.bar("ashlar", lods, axis, at, out, low, high, PLINTH, PLINTH + 0.08, 0.07, "plinth")
    shell.bar("ashlar", lods, axis, at, out, a, b, *BAND, 0.05, "string course")
    shell.bar("ashlar", lods, axis, at, out, a, b, CORNICE[0], CORNICE[0] + 0.15, 0.1, "cornice")
    shell.bar("ashlar", lods, axis, at, out, a - 0.05, b + 0.05, CORNICE[0] + 0.15, CORNICE[1], 0.22, "cornice")
    # Dressed stones up the house's corners, long and short.
    y, n = PLINTH + 0.08, 0
    while y < CORNICE[0] - 0.05:
        top = min(y + 0.36, CORNICE[0])
        long = QUOIN if (n + (axis == "x")) % 2 else QUOIN * 0.62
        for low, high in ((a - 0.03, a + long), (b - long, b + 0.03)):
            shell.bar("ashlar", lods, axis, at, out, low, high, y, top - (0.012 if lod == 0 else 0.0), 0.035, "quoin")
        y, n = top, n + 1


def roof(shell, lod):
    """A hipped roof of shingles, its eaves over the cornice, two chimneys through it."""
    lods = (lod,)
    x0, z0, x1, z1 = HOUSE[0] - 0.55, HOUSE[1] - 0.55, HOUSE[2] + 0.55, HOUSE[3] + 0.55
    rise, half = 5.2, (z1 - z0) / 2
    a, b, middle = x0 + half, x1 - half, (z0 + z1) / 2
    eave = 0.1
    slope = math.hypot(rise, half)
    ridge = rise + eave
    for points, normal, uv in (
            ([(x0, eave, z1), (x1, eave, z1), (b, ridge, middle), (a, ridge, middle)], (0, half, rise), [(x0, 0), (x1, 0), (b, -slope), (a, -slope)]),
            ([(x0, eave, z0), (x1, eave, z0), (b, ridge, middle), (a, ridge, middle)], (0, half, -rise), [(x0, 0), (x1, 0), (b, -slope), (a, -slope)]),
            ([(x0, eave, z0), (x0, eave, z1), (a, ridge, middle)], (-rise, half, 0), [(z0, 0), (z1, 0), (middle, -slope)]),
            ([(x1, eave, z0), (x1, eave, z1), (b, ridge, middle)], (rise, half, 0), [(z0, 0), (z1, 0), (middle, -slope)])):
        shell.face("shingles", lods, points, normal, uv, "slope")
    shell.level("wood_dark", lods, (x0, z0, x1, z1), 0.0, False, name="soffit")
    for axis, line, out, s0, s1 in (("z", z1, 1, x0, x1), ("z", z0, -1, x0, x1), ("x", x0, -1, z0, z1), ("x", x1, 1, z0, z1)):
        shell.upright("wood_dark", lods, axis, line, out, s0, s1, 0.0, eave, "fascia")
    for x, z, foot in ((50.9, 5.0, 0.3), (71.0, -9.2, 0.3), (60.5, 0.4, 3.6)):
        top = ridge + 0.9 if foot > 1 else 4.6
        shell.box("rubble", lods, (x - 0.45, foot, z - 0.6), (x + 0.45, top, z + 0.6), "y", "chimney")
        if lod == 0:
            shell.box("ashlar", lods, (x - 0.53, top - 0.25, z - 0.68), (x + 0.53, top - 0.05, z + 0.68), "x", "chimney cap")
            for dz in (-0.28, 0.28):
                shell.box("clay", lods, (x - 0.13, top - 0.06, z + dz - 0.13), (x + 0.13, top + 0.35, z + dz + 0.13), "y", "pot")


def stairs(shell, which, lod):
    """A flight of oak steps up to the north between its walls; the grand one is open to the hall on the west: a panelled
    side, turned balusters, newels. At the top a panelled parapet closes the well's far end."""
    lods = (lod,)
    x0, z0, x1, z1 = GRAND_STAIRS if which == "grand" else BACK_STAIRS
    grand = which == "grand"
    tread, rise = (z1 - z0) / STEPS, STOREY / STEPS
    wood, dark = ("wood", "wood_ebony") if grand else ("wood_dark", "wood_dark")
    if lod == 2:
        shell.face(wood, lods, [(x0, 0, z1), (x1, 0, z1), (x1, STOREY, z0), (x0, STOREY, z0)], (0, 1, 1), [(x0, 0), (x1, 0), (x1, 7), (x0, 7)])
    else:
        for k in range(STEPS):
            z, y = z1 - k * tread, rise * (k + 1)
            nose = 0.025 if lod == 0 else 0.0
            shell.face(dark, lods, [(x0, y - rise, z), (x1, y - rise, z), (x1, y, z), (x0, y, z)], (0, 0, 1),
                       [(y - rise + k * 0.37, x0), (y - rise + k * 0.37, x1), (y + k * 0.37, x1), (y + k * 0.37, x0)], "riser")
            if lod == 0:
                shell.box(wood, lods, (x0, y - 0.03, z - tread), (x1, y + 0.002, z + nose), "x", "tread")
            else:
                shell.level(wood, lods, (x0, z - tread, x1, z), y, True, turn=True)
    if grand:
        # The closed side, its panelling running on up the flight.
        part = "panel_oak"
        if lod == 2:
            shell.face(part, lods, [(x0, 0, z1), (x0, 0, z0), (x0, STOREY, z0)], (-1, 0, 0), [(z1, 0), (z0, 0), (z0, -STOREY)])
        else:
            for k in range(STEPS):
                z = z1 - k * tread
                shell.upright(part, lods, "x", x0, -1, z - tread, z, 0.0, rise * (k + 1) - 0.03, "string")
        # Its far end, under the landing: seen from the hall's north part.
        shell.upright(part, lods, "z", z0, -1, x0, x1, 0.0, STOREY - 0.3, "string")
    if lod < 2:
        # The rail: on the open side over balusters, on the back stairs along the wall.
        x = x0 + 0.05 if grand else x0 + 0.06
        angle = math.degrees(math.atan2(STOREY, z1 - z0))
        length = math.hypot(STOREY, z1 - z0)
        high = 0.92
        prop, (ax, az) = shell.prop, shell.at
        prop.box((x - ax, STOREY / 2 + high + rise / 2, (z0 + z1) / 2 - az), (0.075 if grand else 0.05, 0.06 if grand else 0.05, length),
                 wood, rotate=(angle, 0, 0), grain="z", lods=lods, name="rail")
        if grand:
            for k in range(STEPS):
                if lod == 1 and k % 2:
                    continue
                y, z = rise * (k + 1), z1 - (k + 0.5) * tread
                if lod == 1:
                    shell.box(wood, lods, (x - 0.02, y, z - 0.02), (x + 0.02, y + high - 0.03, z + 0.02), "y", "baluster")
                    continue
                prop.lathe([(0.024, 0.0), (0.024, 0.1), (0.013, 0.14), (0.026, 0.36), (0.014, 0.6), (0.022, 0.72), (0.022, high - 0.02)], 5,
                           wood, centre=(x - ax, y, z - az), lods=lods, name="baluster", smooth=True)
            for z, y in ((z1 + 0.06, 0.0), (z0 + 0.0, STOREY)):
                shell.box(wood, lods, (x - 0.08, y, z - 0.08), (x + 0.08, y + 1.15, z + 0.08), "y", "newel")
                shell.box(wood, lods, (x - 0.1, y + 1.15, z - 0.1), (x + 0.1, y + 1.19, z + 0.1), "x", "newel")
                if lod == 0:
                    prop.lathe([(0.03, 0.0), (0.075, 0.05), (0.075, 0.09), (0.03, 0.14)], 8, wood, centre=(x - ax, y + 1.19, z - az),
                               lods=lods, name="finial", smooth=True, caps=(False, True))
        else:
            for k in (3, 12, 21):
                z, y = z1 - k * tread, rise * k + high
                shell.box("iron", lods, (x0, y - 0.05, z - 0.015), (x + 0.02, y - 0.02, z + 0.015), "x", "bracket")
    # The first floor's cut edge round the well.
    for line, facing in ((z0, 1), (z1, -1)):
        shell.upright("wood_dark", lods, "z", line, facing, x0, x1, STOREY - 0.3, STOREY + FLOOR, "well")
    # The parapet at the well's far end (the level's railing box stands there).
    y0, y1, z = STOREY, STOREY + 1.0, 8.5
    shell.box("panel_oak" if grand else "wood_dark", lods, (x0, y0, z - 0.07), (x1, y1 - 0.06, z + 0.07), "y", "parapet")
    shell.box(wood, lods, (x0, y1 - 0.06, z - 0.1), (x1, y1, z + 0.1), "x", "parapet rail")


def build(prop, part, name, storey=0):
    variant = {"room": f"room_{name.lower()}", "front": f"front_{name}", "roof": "roof", "stairs": f"stairs_{name}"}[part]
    shell = Shell(prop, origin(variant))
    for lod in range(3):
        if part == "room":
            room(shell, name, storey, lod)
        elif part == "front":
            front(shell, name, lod)
        elif part == "roof":
            roof(shell, lod)
        else:
            stairs(shell, name, lod)
    prop.collide((0, 0.0, 0), (0.5, 0.01, 0.5))  # none of its own in the level (see above)
