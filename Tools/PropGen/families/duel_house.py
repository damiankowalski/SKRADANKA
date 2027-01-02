"""The duel's second map (Scenes/DuelHouse, Tools/BuildDemoProject.py `build_duel_house`): a house of thirteen rooms round an open
courtyard, in a walled garden. The plan below is the level's too. Its rooms are drawn by families/duel.py's hand, from this plan; the
fronts, which that map has not, are here, and so is the steam clock. The walls of `RELIEF` are families/duel_house_stone.py's."""

import importlib.util
import math
from pathlib import Path

from . import garden, manor

FAMILY = "duel_house"
BUDGET = "masonry"
SHARED = True
KIT = ("shape.py", "../families/manor.py", "../families/manor_oak.py", "../families/taproom.py", "../families/duel.py")
PIVOT = "floor"

SIZE = (92.0, 64.0)     # the garden, metres: x to the east, y to the south
HOUSE = (24.0, 16.0, 68.0, 48.0)
TOP = 4.5               # the fronts' height, over every ceiling


def at(x, y):
    """A place on the plan, metres from the garden's north-west corner, as the level has it: its middle is the origin."""
    return x - SIZE[0] / 2, y - SIZE[1] / 2


def _rect(x0, y0, x1, y1):
    return (*at(x0, y0), *at(x1, y1))


ROOMS = {"Kitchen": _rect(24, 16, 35, 27), "Dining room": _rect(35, 16, 47, 27), "Library": _rect(47, 16, 58, 27), "Office": _rect(58, 16, 68, 27),
         "Boiler room": _rect(24, 27, 34, 37), "West gallery": _rect(34, 27, 40, 38), "Courtyard": _rect(40, 27, 52, 38), "East gallery": _rect(52, 27, 58, 38),
         "Wardrobe": _rect(58, 27, 68, 38), "Vault": _rect(24, 37, 34, 48), "Hall": _rect(34, 38, 48, 48), "Salon": _rect(48, 38, 59, 48),
         "Bedroom": _rect(59, 38, 68, 48)}
NAMES = tuple(ROOMS)
GREENHOUSE, STABLE = _rect(8, 24, 16, 33), _rect(76, 34, 85, 43)
WALL = 0.4
INNER = WALL / 2
DOOR, ARCH = (1.4, 2.2), (2.2, 2.5)
CASEMENT = (1.3, 0.7, 2.75)  # an open window: its width, sill and head; a jump takes one through it
DUCT = (0.9, 0.0, 1.25)      # and the duct into the vault: only low enough for one who crouches
# Doorways with a leaf, Door1.. in this order, and open ones: on a wall that runs along y ("x": its line is an x) or along x ("z").
DOORS = tuple((axis, *at(x, y)) for axis, x, y in (
    ("x", 24, 21), ("x", 35, 20), ("x", 47, 23), ("x", 58, 23), ("z", 29, 27), ("z", 44, 27), ("z", 55, 27), ("z", 64, 27), ("x", 24, 32),
    ("x", 34, 31), ("x", 58, 34), ("z", 31, 37), ("z", 45, 38), ("z", 62, 38), ("x", 34, 44), ("x", 59, 45), ("z", 38, 48), ("z", 55, 48)))
ARCHES = tuple((axis, *at(x, y)) for axis, x, y in (("z", 37, 27), ("x", 40, 35), ("x", 52, 30), ("z", 38, 38), ("z", 54, 38), ("x", 48, 42)))
CASEMENTS = tuple((axis, *at(x, y)) for axis, x, y in (("z", 41, 16), ("z", 54, 16), ("x", 68, 20), ("x", 68, 32), ("x", 68, 44)))
DUCTS = (("x", *at(24, 42)),)
# Dark windows, as families/duel.py's: (axis, line, along).
WINDOWS = tuple((axis, at(line, 0)[0] if axis == "x" else at(0, line)[1], at(0, along)[1] if axis == "x" else at(along, 0)[0]) for axis, line, along in (
    ("z", 16, 27.5), ("z", 16, 32), ("z", 16, 37.5), ("z", 16, 44.5), ("z", 16, 50), ("z", 16, 61), ("z", 16, 65.5), ("x", 68, 24.5), ("x", 68, 29),
    ("x", 68, 35.5), ("x", 68, 40.5), ("z", 48, 42), ("z", 48, 45.5), ("z", 48, 51), ("z", 48, 61.5), ("z", 48, 65.5), ("x", 24, 18), ("x", 24, 35)))

STYLES = {
    "Kitchen": {"wall": "kitchen_stone", "floor": "tiles", "trim": "wood_dark", "ceiling": "boards", "beams": ("z", 2.2)},
    "Dining room": {"wall": "plaster_manor", "wainscot": "panel_ground", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
                    "ceiling": "boards", "beams": ("z", 2.4)},
    "Library": {"wall": "wallpaper_ochre", "wainscot": "panel_library", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
                "ceiling": "plaster_manor", "beams": ("x", 1.8)},
    "Office": {"wall": "wallpaper_green", "wainscot": "panel_ground", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
               "ceiling": "plaster_manor", "beams": ("z", 2.4)},
    "Boiler room": {"wall": "front_rubble", "floor": "flags_hall", "trim": "wood_dark", "ceiling": "boards", "beams": ("z", 2.0)},
    "West gallery": {"wall": "plaster_manor", "wainscot": "panel_library", "dado": 1.02, "floor": "flags_hall", "trim": "wood_ebony",
                     "ceiling": "plaster_manor", "beams": ("x", 2.2)},
    "Courtyard": {"wall": "grounds_dressed", "floor": "flags_hall", "trim": "wood_dark", "ceiling": None, "beams": None},
    "East gallery": {"wall": "whitewash", "wainscot": "panel_ground", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_dark",
                     "ceiling": "boards", "beams": ("x", 2.2)},
    "Wardrobe": {"wall": "wallpaper_ochre", "wainscot": "panel_ground", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_dark",
                 "ceiling": "plaster_manor", "beams": ("z", 2.5)},
    "Vault": {"wall": "ashlar", "floor": "flags_hall", "trim": "wood_ebony", "ceiling": "boards", "beams": ("z", 1.7)},
    "Hall": {"wall": "hall_stone", "floor": "flags_hall", "trim": "wood_ebony", "ceiling": "boards", "beams": ("z", 2.0)},
    "Salon": {"wall": "wallpaper_green", "wainscot": "panel_library", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
              "ceiling": "plaster_manor", "beams": ("x", 2.5)},
    "Bedroom": {"wall": "wallpaper_ochre", "wainscot": "panel_library", "dado": 1.02, "floor": "boards_waxed", "trim": "wood_ebony",
                "ceiling": "plaster_manor", "beams": ("z", 2.25)},
}
HEIGHTS = {"Kitchen": 3.4, "Dining room": 3.6, "Library": 3.6, "Office": 3.3, "Boiler room": 3.2, "West gallery": 3.5, "Courtyard": TOP,
           "East gallery": 3.5, "Wardrobe": 3.3, "Vault": 3.1, "Hall": 3.9, "Salon": 3.6, "Bedroom": 3.4}
RELIEF = ("Kitchen", "Boiler room", "Courtyard", "Vault", "Hall")
PANELLED = tuple(name for name in NAMES if "wainscot" in STYLES[name])
ROOFED = tuple(name for name in NAMES if STYLES[name]["ceiling"])
SIDES = {"west": ("x", at(24, 0)[0], -1), "east": ("x", at(68, 0)[0], 1), "north": ("z", at(0, 16)[1], -1), "south": ("z", at(0, 48)[1], 1)}


def key(name):
    return name.lower().replace(" ", "_")


VARIANTS = {**{f"room_{key(name)}": {"kind": "room", "name": name} for name in NAMES},
            **{f"ceiling_{key(name)}": {"kind": "ceiling", "name": name} for name in ROOFED},
            **{f"panels_{key(name)}": {"kind": "panels", "name": name} for name in PANELLED},
            **{f"front_{side}": {"kind": "front", "name": side} for side in SIDES},
            "steam_clock": {"kind": "steam_clock"},
            "tall_hedge": {"kind": "hedge", "size": (4.0, 2.8, 1.2), "seed": 21},
            "yew": {"kind": "hedge", "size": (2.4, 3.8, 2.4), "seed": 22}}  # clipped to a block


def rect(name):
    return ROOMS[name]


def origin(name):
    if name in SIDES:
        axis, line, out = SIDES[name]
        x0, z0, x1, z1 = _rect(*HOUSE)
        across, along = line + out * 0.06, (z0 + z1) / 2 if axis == "x" else (x0 + x1) / 2
        return (across, along) if axis == "x" else (along, across)
    x0, z0, x1, z1 = ROOMS[name]
    return (x0 + x1) / 2, (z0 + z1) / 2


def openings(axis, line, a, b):
    """Everything open in a wall between a and b: (from, to, low, high)."""
    out = []
    for group, (wide, low, high) in ((DOORS, (DOOR[0], 0.0, DOOR[1])), (ARCHES, (ARCH[0], 0.0, ARCH[1])), (CASEMENTS, CASEMENT), (DUCTS, DUCT)):
        for on, x, z in group:
            line_at, along = (x, z) if on == "x" else (z, x)
            if on == axis and abs(line_at - line) < 1e-6 and a < along < b:
                out.append((along - wide / 2, along + wide / 2, low, high))
    return sorted(out)


def doorways(axis, line, a, b):
    return [hole for hole in openings(axis, line, a, b) if hole[2] == 0.0]


def casements(axis, line, a, b):
    return [hole for hole in openings(axis, line, a, b) if hole[2] > 0.0]


def _hand():
    """families/duel.py once more, with this house's plan for its own: its functions draw these rooms."""
    spec = importlib.util.spec_from_file_location("families.duel_house_hand", Path(__file__).with_name("duel.py"))
    hand = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(hand)
    dark = hand.panes
    for name in ("NAMES", "WINDOWS", "STYLES", "HEIGHTS", "RELIEF", "PANELLED", "rect", "origin", "doorways"):
        setattr(hand, name, globals()[name])
    hand.panes = lambda axis, line, a, b: dark(axis, line, a, b) + casements(axis, line, a, b)
    return hand


HAND = _hand()
runs, panes, windows, DROP = HAND.runs, HAND.panes, HAND.windows, HAND.DROP


def build(prop, kind, name=None, size=None, seed=0):
    if kind == "hedge":
        return garden.hedge(prop, size, seed)
    if kind == "steam_clock":
        return steam_clock(prop)
    shell = manor.Shell(prop, origin(name))
    if kind == "front":
        front(shell, name)
    else:
        {"room": HAND.room, "ceiling": HAND.ceiling, "panels": HAND.panels}[kind](prop, shell, name)
        if kind == "room":
            for lod in range(3):
                for axis, line, facing, a, b in runs(name):
                    open_windows(shell, lod, axis, line, facing, a, b, STYLES[name]["trim"])
    prop.collide((0, 0, 0), (0.1, 0.01, 0.1))


def open_windows(shell, lod, axis, line, side, a, b, frame):
    at_face = line + side * INNER
    for s0, s1, low, high in casements(axis, line, a, b):
        shell.reveal(frame, (lod,), axis, at_face, -side, s0, s1, low, high, INNER, sill=True)
        if lod < 2:
            shell.surround(frame, (lod,), axis, at_face, side, s0, s1, low, high, 0.13, 0.045, foot=True)


def front(shell, side):
    """One side of the house as the garden sees it: rubble on a plinth, dressed stones round what is open, a parapet."""
    axis, line, out = SIDES[side]
    x0, z0, x1, z1 = _rect(*HOUSE)
    a, b = (z0, z1) if axis == "x" else (x0, x1)
    face = line + out * INNER
    low, high = a - INNER, b + INNER
    doors, glazed = doorways(axis, line, a, b), windows(axis, line, a, b)
    for lod in range(3):
        lods = (lod,)
        shell.pierced("front_rubble", lods, axis, face, out, low, high, 0.0, TOP + 0.5, doors + panes(axis, line, a, b))
        for s in glazed:
            shell.window(axis, face, out, s, 0.0, "ashlar", False, lod, glass="night_pane")
        open_windows(shell, lod, axis, line, out, a, b, "ashlar")
        for s0, s1, _, top in doors:
            shell.reveal("ashlar", lods, axis, face, -out, s0, s1, 0.0, top, INNER)
            points = [(face, s0), (line, s0), (line, s1), (face, s1)]
            shell.face("flags", lods, [(c, manor.FLOOR, s) if axis == "x" else (s, manor.FLOOR, c) for c, s in points], (0, 1, 0), points, "threshold")
            if lod < 2:
                shell.surround("ashlar", lods, axis, face, out, s0, s1, 0.0, top, 0.2, 0.06)
        # The parapet's back and top: the camera never stands over it, the moon does.
        shell.bar("ashlar", lods, axis, face - out * WALL, out, low, high, TOP + 0.5, TOP + 0.62, WALL + 0.1, "coping")
        shell.bar("ashlar", lods, axis, face, out, low, high, TOP - 0.15, TOP, 0.12, "cornice")
        if lod == 2:
            continue
        shell.bar("ashlar", lods, axis, face, out, low, high, TOP - 0.3, TOP - 0.15, 0.06, "cornice")
        for s0, s1 in manor.spans(low, high, [(d0 - 0.2, d1 + 0.2) for d0, d1, *_ in doors]):
            shell.bar("ashlar", lods, axis, face, out, s0, s1, 0.0, 0.42, 0.05, "plinth")
        for k in range(12 if lod == 0 else 0):  # the corner stones, long and short in turn
            wide = 0.5 if k % 2 else 0.3
            y = 0.42 + k * (TOP - 0.72) / 12
            for s0, s1 in ((low, low + wide), (high - wide, high)):
                shell.bar("ashlar", lods, axis, face, out, s0, s1, y + 0.01, y + (TOP - 0.72) / 12 - 0.01, 0.035, "quoin")


def steam_clock(prop):
    """A steam clock, 3 m high: a stone foot, a brass boiler with its gauge, a case with four dials under a copper hood, whistles."""
    for lods, sides in (((0,), 20), ((1,), 10), ((2,), 6)):
        prop.lathe([(0.62, 0.0), (0.62, 0.12), (0.55, 0.16), (0.55, 0.3), (0.5, 0.34)], sides, "ashlar", lods=lods, name="foot", caps=(True, True))
        prop.lathe([(0.34, 0.34), (0.42, 0.42), (0.42, 1.12), (0.34, 1.24), (0.16, 1.3), (0.14, 1.9)], sides, "brass", lods=lods, name="boiler", caps=(True, True), smooth=True)
        prop.lathe([(0.52, 2.6), (0.44, 2.68), (0.2, 2.82), (0.07, 2.9), (0.05, 2.98), (0.02, 3.0)], sides, "copper", lods=lods, name="hood", caps=(True, True), smooth=True)
        for y in (0.5, 1.06):
            prop.lathe([(0.42, y - 0.03), (0.445, y), (0.42, y + 0.03)], sides, "copper", lods=lods[:1] if lods[0] < 2 else (), name="hoop") if lods[0] < 2 else None
    prop.box((0, 2.25, 0), (0.72, 0.72, 0.72), "wood_ebony", name="case")
    for face in range(4):
        a = math.radians(90 * face)
        out = (math.sin(a), math.cos(a))
        side = (math.cos(a), -math.sin(a))

        def place(s, y, d):
            return out[0] * d + side[0] * s, y, out[1] * d + side[1] * s

        for lods, n in (((0,), 24), ((1,), 12)):
            prop.lathe([(0.31, 0.0), (0.31, 0.03)], n, "brass", centre=place(0, 2.25, 0.36), rotate=(90, 90 * face, 0), lods=lods, name="rim", caps=(True, True))
            prop.lathe([(0.27, 0.0), (0.27, 0.036)], n, "dial", centre=place(0, 2.25, 0.36), rotate=(90, 90 * face, 0), lods=lods, name="dial", caps=(True, True))
        for length, turn in ((0.15, 52), (0.22, -38)):
            r = math.radians(turn)
            prop.box(place(math.sin(r) * length / 2, 2.25 + math.cos(r) * length / 2, 0.402), (0.018, length, 0.008), "iron", rotate=(0, 90 * face, -turn), lods=(0,), name="hand")
        for s in (-1, 1):  # the whistles and their pipes at the corners
            if s < 0:
                x, y, z = place(0.4, 2.1, 0.4)
                prop.box((x, 1.75, z), (0.05, 1.7, 0.05), "copper", grain="y", lods=(0, 1), name="pipe")
                prop.box((x, 2.66, z), (0.08, 0.16, 0.08), "brass", lods=(0, 1), name="whistle")
    prop.box((0, 0.8, 0.44), (0.2, 0.2, 0.05), "brass", lods=(0, 1), name="gauge")
    prop.collide((0, 1.5, 0), (1.2, 3.0, 1.2))
