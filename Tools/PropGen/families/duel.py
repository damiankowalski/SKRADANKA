"""The duel's nine rooms (Scenes/DuelLab, Tools/BuildDemoProject.py `build_duel_lab`) drawn over their plain boxes the way the
mayor's manor is over its own (families/manor.py, whose shell this is built with): walls with their openings, dark windows, floors,
ceilings on hewn beams, panelling, mouldings, and the stands of the torches and the lamps. The plan below is the level's too.

Drawn only: what bodies, light and eyes meet are the level's boxes, whose faces lie where these walls are. So a piece never stands
further out of a wall than a skirting does. The walls of the rooms in `RELIEF` are families/duel_stone.py's."""

import math

from propgen import shape

from . import manor, manor_oak, taproom

FAMILY = "duel"
BUDGET = "hero"
SHARED = True
KIT = ("shape.py", "../families/manor.py", "../families/manor_oak.py", "../families/taproom.py")
PIVOT = "floor"

# The plan: metres, rooms in three rows of three from the north-west, walls centred on the lines.
COLUMNS, ROWS = (-22.0, -7.5, 7.5, 22.0), (-16.0, -5.5, 5.5, 16.0)
NAMES = ("Library", "Hall", "Treasury", "Kitchen", "Courtyard", "Guardroom", "Cellar", "Entry", "Chapel")
WALL = 0.4
INNER = WALL / 2
# Where a wall is open: (x, z). Six of them have a door, Door1 to Door6 in this order; every room keeps an open way in.
DOORS = ((-7.5, 3.0), (4.4, -5.5), (17.0, -5.5), (-12.0, 5.5), (7.5, 8.6), (-17.0, -5.5))
DOOR, ARCH = (1.4, 2.2), (2.2, 2.5)  # width and height of a doorway with a door and of one without
ALONG_Z = {-7.5: (-13.0, -2.6, 3.0, 12.6), 7.5: (-8.6, 2.0, 8.6)}  # the walls along z: where they are open
ALONG_X = {-5.5: (-17.0, -3.2, 4.4, 17.0), 5.5: (-12.0, 3.0, 12.5)}
OPENINGS = [(x, z, *(DOOR if (x, z) in DOORS else ARCH)) for x, z in
            [(x, z) for x, at in ALONG_Z.items() for z in at] + [(x, z) for z, at in ALONG_X.items() for x in at]]
# Dark windows in the outer walls, clear of what stands before them: (axis, line, along).
WINDOWS = (("z", -16.0, -17.0), ("z", -16.0, -0.5), ("z", -16.0, 13.5), ("x", -22.0, -10.5), ("x", -22.0, 3.4), ("x", 22.0, -9.5),
           ("x", 22.0, 1.0), ("x", 22.0, 10.5), ("z", 16.0, 2.5), ("z", 16.0, 11.5), ("z", 16.0, 17.5))

# As manor.STYLES; `ceiling`: its material between the beams ("boards": oak); beams: the axis they run along, how many metres apart.
STYLES = {
    "Library": {"wall": "wallpaper_ochre", "wainscot": "panel_library", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
                "ceiling": "plaster_manor", "beams": ("x", 1.75)},
    "Hall": {"wall": "hall_stone", "floor": "flags_hall", "trim": "wood_ebony", "ceiling": "boards", "beams": ("z", 1.8)},
    "Treasury": {"wall": "wallpaper_green", "wainscot": "panel_ground", "dado": 1.02, "floor": "flags_hall", "trim": "wood_ebony",
                 "ceiling": "plaster_manor", "beams": ("z", 2.4)},
    "Kitchen": {"wall": "kitchen_stone", "floor": "tiles", "trim": "wood_dark", "ceiling": "boards", "beams": ("z", 2.4)},
    "Courtyard": {"wall": "grounds_dressed", "floor": "flags_hall", "trim": "wood_dark", "ceiling": "boards", "beams": ("z", 3.0)},
    "Guardroom": {"wall": "whitewash", "wainscot": "panel_ground", "dado": 1.02, "floor": "flags_hall", "trim": "wood_dark",
                  "ceiling": "boards", "beams": ("z", 2.4)},
    "Cellar": {"wall": "front_rubble", "floor": "flags_hall", "trim": "wood_dark", "ceiling": "boards", "beams": ("z", 2.0)},
    "Entry": {"wall": "plaster_manor", "wainscot": "panel_library", "dado": 1.02, "floor": "tiles", "trim": "wood_ebony",
              "ceiling": "plaster_manor", "beams": ("x", 2.1)},
    "Chapel": {"wall": "ashlar", "floor": "tiles_blue", "trim": "wood_ebony", "ceiling": "plaster_manor", "beams": ("z", 3.6)},
}
# How high each room is: low cellar, tall chapel. Each has room for a window (2.6) under its cornice.
HEIGHTS = {"Library": 3.4, "Hall": 3.7, "Treasury": 3.0, "Kitchen": 3.2, "Courtyard": 3.7, "Guardroom": 2.9, "Cellar": 2.8, "Entry": 3.2, "Chapel": 4.2}
RELIEF = ("Hall", "Kitchen", "Courtyard", "Cellar", "Chapel")
PANELLED = ("Library", "Treasury", "Guardroom", "Entry")  # raised panels under their rail
DROP, BEAM = 0.2, 0.22   # a beam's height under the ceiling and its width: over the camera's highest place

VARIANTS = {**{f"room_{name.lower()}": {"kind": "room", "name": name} for name in NAMES},
            **{f"ceiling_{name.lower()}": {"kind": "ceiling", "name": name} for name in NAMES},
            **{f"panels_{name.lower()}": {"kind": "panels", "name": name} for name in PANELLED},
            "case": {"kind": "case"}, "torch_stand": {"kind": "torch_stand"}, "lamp_stand": {"kind": "lamp_stand"}, "pedestal": {"kind": "pedestal"}}


def rect(name):
    row, column = divmod(NAMES.index(name), 3)
    return COLUMNS[column], ROWS[row], COLUMNS[column + 1], ROWS[row + 1]


def origin(name):
    x0, z0, x1, z1 = rect(name)
    return (x0 + x1) / 2, (z0 + z1) / 2


def runs(name):
    """Its walls seen from inside: (axis, line, facing, from, to), between their neighbours' faces."""
    x0, z0, x1, z1 = rect(name)
    return [(axis, line, facing, a + INNER, b - INNER) for axis, line, facing, a, b in
            (("x", x0, 1, z0, z1), ("x", x1, -1, z0, z1), ("z", z0, 1, x0, x1), ("z", z1, -1, x0, x1))]


def doorways(axis, line, a, b):
    """A wall's openings between a and b: (from, to, 0, top)."""
    return [(s - w / 2, s + w / 2, 0.0, top) for s, w, top in manor.holes_on(axis, line, OPENINGS) if a < s < b]


def windows(axis, line, a, b):
    """The middles of a wall's windows between a and b."""
    return [s for on, at, s in WINDOWS if on == axis and at == line and a < s < b]


def panes(axis, line, a, b):
    w, h, sill = manor.WINDOW
    return [(s - w / 2, s + w / 2, sill, sill + h) for s in windows(axis, line, a, b)]


def build(prop, kind, name=None):
    if name:
        shell = manor.Shell(prop, origin(name))
        {"room": room, "ceiling": ceiling, "panels": panels}[kind](prop, shell, name)
        prop.collide((0, 0, 0), (0.1, 0.01, 0.1))
    else:
        {"torch_stand": torch_stand, "lamp_stand": lamp_stand, "pedestal": pedestal, "case": case}[kind](prop)


def room(prop, shell, name):
    style = STYLES[name]
    trim, ceil = style["trim"], HEIGHTS[name]
    x0, z0, x1, z1 = rect(name)
    for lod in range(3):
        lods = (lod,)
        for axis, line, facing, a, b in runs(name):
            at = line + facing * INNER
            holes, glazed = doorways(axis, line, a, b), windows(axis, line, a, b)
            glass = panes(axis, line, a, b)
            foot = style["dado"] if style.get("wainscot") else 0.0
            if foot:
                shell.pierced(style["wainscot"], lods, axis, at, facing, a, b, 0.0, foot, holes + glass)
            if name not in RELIEF:
                shell.pierced(style["wall"], lods, axis, at, facing, a, b, foot, HEIGHTS[name], holes + glass)
            for s in glazed:
                shell.window(axis, at, facing, s, 0.0, trim, False, lod, glass="night_pane")
            for s0, s1, _, top in holes:
                shell.reveal(trim, lods, axis, at, -facing, s0, s1, 0.0, top, INNER)
                points = [(at, s0), (line, s0), (line, s1), (at, s1)]
                shell.face(style["floor"], lods, [(c, manor.FLOOR, s) if axis == "x" else (s, manor.FLOOR, c) for c, s in points], (0, 1, 0),
                           [((c, s) if axis == "x" else (s, c)) for c, s in points], "threshold")
                if lod < 2:
                    shell.surround(trim, lods, axis, at, facing, s0, s1, 0.0, top, 0.12, 0.035)
            if lod == 2:
                continue
            doors = [(s0 - 0.12, s1 + 0.12) for s0, s1, *_ in holes]
            for low, high in manor.spans(a, b, doors) if lod == 0 or foot else []:
                shell.bar(trim, lods, axis, at, facing, low, high, 0.0, 0.16, 0.025, "skirting")
                if lod == 0:
                    shell.bar(trim, lods, axis, at, facing, low, high, 0.16, 0.185, 0.014, "skirting")
            if style.get("dado"):
                y = style["dado"]
                for low, high in manor.spans(a, b, doors + [(s0 - 0.16, s1 + 0.16) for s0, s1, *_ in glass]):
                    shell.bar(trim, lods, axis, at, facing, low, high, y, y + 0.07, 0.03, "dado")
                    if lod == 0:
                        shell.bar(trim, lods, axis, at, facing, low, high, y - 0.04, y, 0.015, "dado")
            for y0, y1, depth in ((ceil - 0.08, ceil, 0.1), (ceil - 0.16, ceil - 0.08, 0.05))[:2 - lod]:
                shell.bar(trim, lods, axis, at, facing, a, b, y0, y1, depth, "cornice")
        shell.level(style["floor"], lods, (x0 + INNER, z0 + INNER, x1 - INNER, z1 - INNER), manor.FLOOR, True)


def ceiling(prop, shell, name):
    """Plaster or boards on hewn beams; its pivot at the beams' undersides."""
    style = STYLES[name]
    x0, z0, x1, z1 = rect(name)
    hx, hz = (x1 - x0) / 2 - INNER, (z1 - z0) / 2 - INNER
    if style["ceiling"] == "boards":
        taproom.boards(prop, hx, hz, "beam_oak", up=False, at=(0.0, DROP, 0.0))
    else:
        inner = (x0 + INNER, z0 + INNER, x1 - INNER, z1 - INNER)
        for lod in range(3):
            shell.level(style["ceiling"], (lod,), inner, DROP, False, name="ceiling")
    axis, step = style["beams"]
    across, along = (hx, hz) if axis == "z" else (hz, hx)
    count = max(1, round(2 * across / step))
    for k in range(count + 1):
        s = max(-across + BEAM / 2 - 0.05, min(across - BEAM / 2 + 0.05, -across + 2 * across * k / count))
        for lods, pieces, chamfer, wobble in (((0,), 7, 0.026, 0.007), ((1,), 3, 0.026, 0.0), ((2,), 1, 0.0, 0.0)):
            ends = [(s, DROP / 2, end) if axis == "z" else (end, DROP / 2, s) for end in (-along - 0.02, along + 0.02)]
            taproom.timber(prop, *ends, BEAM, DROP - 2 * wobble, lods, pieces, chamfer, wobble, name="beam")


def panels(prop, shell, name):
    """Raised oak panels from the skirting to the rail (manor_oak.panel)."""
    metres = prop.materials["panel_field"]["metres_per_repeat"]
    base, top = 0.2, STYLES[name]["dado"] - 0.05
    targets = [(shape.part(prop, "panel_field", (lod,), "panels"), shape.part(prop, "wood_ebony", (lod,), "grooves") if lod < 2 else None) for lod in range(3)]
    for axis, line, facing, a, b in runs(name):
        at = line + facing * INNER
        blocked = [(s0 - 0.14, s1 + 0.14) for s0, s1, *_ in doorways(axis, line, a, b)]
        for s0, s1 in manor.spans(a, b, blocked):
            count = max(1, round((s1 - s0) / manor_oak.BAY))
            wide = (s1 - s0) / count
            if wide < 0.32:
                continue
            glass = [(g0 - 0.17, g1 + 0.17) for g0, g1, *_ in panes(axis, line, a, b)]
            for k in range(count):
                low, high = s0 + k * wide, s0 + (k + 1) * wide
                under = any(low < g1 and high > g0 for g0, g1 in glass)
                manor_oak.panel(prop, shell, targets, metres, axis, at, facing, low + manor_oak.STILE, high - manor_oak.STILE, 0.0,
                                (min(top, manor.WINDOW[2] - 0.12) if under else top) - base)


# The stands ------------------------------------------------------------------------------------------------------------------

def feet(prop, reach, thick, material):
    for k in range(3):
        a = 2 * math.pi * k / 3 + 0.3
        prop.box((math.cos(a) * reach / 2, 0.05, math.sin(a) * reach / 2), (reach, thick, thick), material,
                 rotate=(0, -math.degrees(a), -14), lods=(0, 1), name="foot")
        prop.box((math.cos(a) * reach, thick / 2, math.sin(a) * reach), (thick * 1.8, thick, thick * 1.8), material,
                 rotate=(0, -math.degrees(a), 0), lods=(0,), name="toe")


def torch_stand(prop):
    """A wrought iron stand for a torch: three feet, a twisted stem, the basket that holds the pitch-soaked head (the flame at 1.28)."""
    iron = "cast_iron"
    feet(prop, 0.2, 0.026, iron)
    for lods, sides in (((0,), 10), ((1,), 6), ((2,), 3)):
        prop.lathe([(0.03, 0.0), (0.034, 0.06), (0.018, 0.12), (0.016, 0.52), (0.03, 0.55), (0.03, 0.59), (0.016, 0.62), (0.016, 0.98),
                    (0.034, 1.01), (0.02, 1.05)], sides, iron, lods=lods, name="stem", caps=(True, True), smooth=True)
        prop.lathe([(0.03, 1.04), (0.055, 1.12), (0.062, 1.2), (0.05, 1.26), (0.02, 1.28)], sides, "pitch", lods=lods, name="head", caps=(True, True), smooth=True)
    for k in range(6):
        a = 2 * math.pi * k / 6
        prop.box((math.cos(a) * 0.066, 1.13, math.sin(a) * 0.066), (0.01, 0.2, 0.014), iron, rotate=(0, -math.degrees(a), -10), lods=(0,), name="basket")
    for y, r in ((1.09, 0.06), (1.2, 0.078)):
        prop.lathe([(r, y - 0.009), (r + 0.008, y), (r, y + 0.009)], 12, iron, lods=(0, 1), name="hoop")


def lamp_stand(prop):
    """A brass standard for one of the electric lamps: a heavy foot, a slender stem, the socket the globe sits in (its middle at 1.75)."""
    for lods, sides in (((0,), 16), ((1,), 8), ((2,), 3)):
        prop.lathe([(0.15, 0.0), (0.15, 0.025), (0.11, 0.045), (0.06, 0.07), (0.024, 0.13), (0.02, 0.3), (0.034, 0.33), (0.02, 0.36), (0.015, 0.9),
                    (0.03, 0.94), (0.03, 0.97), (0.015, 1.01), (0.014, 1.5), (0.04, 1.54), (0.05, 1.6), (0.07, 1.63), (0.07, 1.65), (0.03, 1.66)],
                   sides, "brass", lods=lods, name="standard", caps=(True, True), smooth=True)


def pedestal(prop):
    """A dressed stone pedestal, 0.6 m wide and 0.9 m high."""
    prop.box((0, 0.06, 0), (0.6, 0.12, 0.6), "ashlar", name="plinth")
    prop.box((0, 0.46, 0), (0.5, 0.7, 0.5), "ashlar", grain="y", name="shaft")
    prop.box((0, 0.14, 0), (0.54, 0.04, 0.54), "ashlar", lods=(0, 1), name="moulding")
    prop.box((0, 0.79, 0), (0.54, 0.05, 0.54), "ashlar", lods=(0, 1), name="moulding")
    prop.box((0, 0.855, 0), (0.6, 0.09, 0.6), "ashlar", name="slab")
    for face in range(4):
        a = math.radians(90 * face)
        for u in (-0.17, 0.17):
            prop.box((math.cos(a) * 0.253 - math.sin(a) * u, 0.46, math.sin(a) * 0.253 + math.cos(a) * u), (0.012, 0.52, 0.03), "ashlar",
                     rotate=(0, -90 * face, 0), lods=(0,), name="field")
        for y in (0.21, 0.71):
            prop.box((math.cos(a) * 0.253, y, math.sin(a) * 0.253), (0.012, 0.03, 0.37), "ashlar", rotate=(0, -90 * face, 0), lods=(0,), name="field")


def case(prop):
    """A display case, 1.5 x 0.7 m and 0.95 high: ebony legs, a panelled chest, red velvet in a brass rim; what lies on it is the level's."""
    wide, deep, top = 1.5, 0.7, 0.95
    for x in (-1, 1):
        for z in (-1, 1):
            prop.box((x * (wide / 2 - 0.045), 0.2, z * (deep / 2 - 0.045)), (0.07, 0.4, 0.07), "wood_ebony", grain="y", lods=(0, 1), name="leg")
    prop.box((0, 0.63, 0), (wide - 0.04, 0.5, deep - 0.04), "wood_dark", name="chest")
    prop.box((0, 0.4, 0), (wide, 0.05, deep), "wood_ebony", lods=(0, 1), name="foot")
    prop.box((0, 0.9, 0), (wide, 0.06, deep), "wood_ebony", name="lid")
    prop.box((0, 0.932, 0), (wide - 0.12, 0.012, deep - 0.12), "velvet_red", lods=(0, 1), name="velvet")
    for z in (-1, 1):
        prop.box((0, 0.94, z * (deep / 2 - 0.05)), (wide - 0.08, 0.02, 0.02), "brass", lods=(0, 1), name="rim")
        for k in (-1, 0, 1):
            prop.box((k * 0.46, 0.64, z * (deep / 2 - 0.018)), (0.38, 0.34, 0.012), "wood_ebony", lods=(0,), name="panel")
    for x in (-1, 1):
        prop.box((x * (wide / 2 - 0.05), 0.94, 0), (0.02, 0.02, deep - 0.08), "brass", lods=(0, 1), name="rim")
