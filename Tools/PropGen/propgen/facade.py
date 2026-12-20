"""The facade dressing kit: what dresses a row of house fronts (shutters, window boxes, plants by the doors, ivy, rain
pipes, weeds) and where along each front, by rules instead of by hand.

The kit decides *what* and *where along the front*; the scene stands each piece on its own walls (how far out, how
high: `Placement.along`, `storey` and `offset` are all it needs). It knows the fronts only through `Facade`: the
openings, what is fixed on the walls already (lanterns, signs, stacked stock), and where one house meets the next.

Rules (`Rules`, a fixed seed: the same plan dresses the same way every time):
* Nothing in a doorway or in front of one; nothing over a window but its own shutters and box.
* An open pair of shutters needs the wall beside its window clear; else it is closed, or left out. A lit window's
  shutters are never closed (people are up); at most `hanging` shutters hang from their last hinge.
* Window boxes under ground-floor windows only; plants in pots or tubs beside doors, never before them.
* Ivy on the ground floor's stone where nothing else is, clear of lanterns (their heat) by `ivy_clearance`, on one
  house (never across a joint); its corner variant at the fronts' ends.
* Rain pipes where houses meet, clear of openings; splashes under them keep weeds away.
* Weeds and dry tufts at the walls' feet and along a kerb, never before a door or on a planter.
"""

from __future__ import annotations

import random
from dataclasses import dataclass, field

GROUND, UPPER, FOOT = "ground", "upper", "foot"  # a front's storeys, and the ground at its foot


@dataclass(frozen=True)
class Opening:
    kind: str           # "door" or "window"
    storey: str         # GROUND or UPPER
    centre: float       # along the front (metres)
    width: float
    lit: bool = False   # a lit window: its shutters stay open


@dataclass(frozen=True)
class Fixture:
    """Something already on a storey's wall or at the foot (a lantern, a sign, stacked crates): the kit keeps clear."""
    storey: str
    centre: float
    half: float
    kind: str = "fixture"


@dataclass
class Facade:
    name: str                       # names the placements ("W": Street_ShutterW...)
    start: float                    # the front runs from start to end along its axis
    end: float
    openings: list[Opening] = field(default_factory=list)
    fixtures: list[Fixture] = field(default_factory=list)
    joints: list[float] = field(default_factory=list)  # where one house meets the next: rain pipes' places
    kerb: float | None = None       # how far out from the wall's foot a kerb runs (weeds along it), None: none


@dataclass(frozen=True)
class Rules:
    seed: int = 1
    shutters: float = 0.85          # the share of windows with shutters
    closed: float = 0.3             # of those, the share closed (never over a lit window)
    hanging: int = 1                # at most this many hang from their last hinge, in the whole row
    window_boxes: float = 0.35      # the share of ground-floor windows with a box under them
    door_plants: float = 0.5        # the share of doors with a pot or a tub beside them
    ivy: float = 0.5                # the chance a clear stretch of ground-floor wall has ivy
    ivy_clearance: float = 0.6      # metres of bare wall between ivy and a lantern (or anything fixed on the wall)
    ivy_to_openings: float = 0.25   # and between ivy and a door's or a window's frame, or a shutter
    pipes: float = 0.35             # the share of house joints with a rain pipe
    weeds: float = 0.4              # tufts per metre of wall foot (and of kerb)
    gap: float = 0.1                # metres kept between pieces on a wall


@dataclass(frozen=True)
class Placement:
    kind: str           # "shutter", "window_box", "planter", "ivy", "pipe", "weeds"
    family: str         # PropGen family ("pipe": none, the scene builds it)
    variant: str        # e.g. "upper_open", "pot"; for a shutter: storey and state
    facade: str
    storey: str         # GROUND, UPPER or FOOT
    along: float        # the piece's centre along the front
    offset: float = 0.0  # metres out from the wall's foot (FOOT pieces: weeds by the wall or by the kerb)
    opening: Opening | None = None  # a shutter's or a box's window


class _Wall:
    """The taken stretches of one storey of one front."""

    def __init__(self):
        self.taken: list[tuple[float, float, str]] = []

    def free(self, a: float, b: float, gap: float = 0.0, own: tuple[float, float] | None = None,
             gaps: dict[str, float] | None = None) -> bool:
        """Nothing taken within `gap` of [a, b] (`gaps`: another for some kinds of thing; `own`: a stretch that may
        touch it, a shutter's own window)."""
        def clear(lo, hi, what):
            g = (gaps or {}).get(what, gap)
            return b + g <= lo or a - g >= hi or (lo, hi) == own
        return all(clear(lo, hi, what) for lo, hi, what in self.taken)

    def take(self, a: float, b: float, what: str):
        self.taken.append((a, b, what))


# The sizes the kit needs: half a piece's width along the wall, by (family, variant). The scene reads them from
# PropGen's provenance (bounds); tests pass their own. A variant left out is never placed (no ground_hanging shutter:
# no ground-floor shutter hangs).
Sizes = dict[tuple[str, str], float]

SHUTTER_STATES = ("open", "closed", "hanging")
IVY = ("patch", "tall")           # on open stone
IVY_CORNER = "corner"             # at a front's end
PLANTS = ("pot", "tub")
WEEDS = ("tuft", "tuft_dry")


def dress(facades: list[Facade], rules: Rules, sizes: Sizes) -> list[Placement]:
    """Every piece for every front, in a fixed order (pipes, shutters, boxes, plants, ivy, weeds)."""
    rng = random.Random(rules.seed)
    placements: list[Placement] = []
    walls = {f.name: {GROUND: _Wall(), UPPER: _Wall(), FOOT: _Wall()} for f in facades}
    hanging = 0
    for facade in facades:
        wall = walls[facade.name]
        for opening in facade.openings:
            half = opening.width / 2
            wall[opening.storey].take(opening.centre - half, opening.centre + half, opening.kind)
            if opening.kind == "door":  # the doorway's ground: nothing stands before it
                wall[FOOT].take(opening.centre - half - 0.2, opening.centre + half + 0.2, "doorway")
        for fixture in facade.fixtures:
            wall[fixture.storey].take(fixture.centre - fixture.half, fixture.centre + fixture.half, fixture.kind)

    # Rain pipes where houses meet (down both storeys; their splash at the foot).
    for facade in facades:
        wall = walls[facade.name]
        for joint in facade.joints:
            if rng.random() >= rules.pipes:
                continue
            if not all(wall[s].free(joint - 0.06, joint + 0.06, 0.15) for s in (GROUND, UPPER)):
                continue
            for storey in (GROUND, UPPER):
                wall[storey].take(joint - 0.06, joint + 0.06, "pipe")
            wall[FOOT].take(joint - 0.3, joint + 0.3, "splash")
            placements.append(Placement("pipe", "", "iron", facade.name, GROUND, joint))

    # Shutters: open where the wall beside the window is clear, else closed (not over a lit window), else none.
    for facade in facades:
        wall = walls[facade.name]
        for opening in facade.openings:
            if opening.kind != "window" or rng.random() >= rules.shutters:
                continue
            roll = rng.random()
            wanted = "closed" if roll < rules.closed and not opening.lit else "open"
            can_hang = ("shutter", f"{opening.storey}_hanging") in sizes  # a family without one never hangs them
            if wanted == "open" and hanging < rules.hanging and not opening.lit and rng.random() < 0.12 and can_hang:
                wanted = "hanging"
            for state in dict.fromkeys((wanted, "closed" if not opening.lit else None, None)):
                if state is None:
                    break
                variant = f"{opening.storey}_{state}"
                half = sizes[("shutter", variant)]
                a, b = opening.centre - half, opening.centre + half
                # Its own window is under it: only the wall beside the window has to be clear.
                beside = [(a, opening.centre - opening.width / 2), (opening.centre + opening.width / 2, b)]
                own = (opening.centre - opening.width / 2, opening.centre + opening.width / 2)
                if all(lo >= hi or wall[opening.storey].free(lo, hi, rules.gap, own) for lo, hi in beside):
                    for lo, hi in beside:
                        if lo < hi:
                            wall[opening.storey].take(lo, hi, "shutter")
                    hanging += state == "hanging"
                    placements.append(Placement("shutter", "shutter", variant, facade.name, opening.storey,
                                                opening.centre, opening=opening))
                    break

    # Window boxes under ground-floor windows.
    for facade in facades:
        for opening in facade.openings:
            if opening.kind == "window" and opening.storey == GROUND and rng.random() < rules.window_boxes:
                placements.append(Placement("window_box", "planter", "window_box", facade.name, GROUND, opening.centre,
                                            opening=opening))

    # A pot or a tub beside a door, on whichever side is clear.
    for facade in facades:
        wall = walls[facade.name]
        for opening in facade.openings:
            if opening.kind != "door" or rng.random() >= rules.door_plants:
                continue
            variant = rng.choice(PLANTS)
            half = sizes[("planter", variant)]
            for direction in rng.sample((-1, 1), 2):
                centre = opening.centre + direction * (opening.width / 2 + 0.2 + rules.gap + half + 0.02)
                if facade.start + half <= centre <= facade.end - half and wall[FOOT].free(centre - half, centre + half, rules.gap):
                    wall[FOOT].take(centre - half, centre + half, "planter")
                    placements.append(Placement("planter", "planter", variant, facade.name, FOOT, centre, offset=half + 0.02))
                    break

    # Ivy on the ground floor's clear stone, on one house: the corner variant at the fronts' ends, the others between.
    for facade in facades:
        wall = walls[facade.name][GROUND]
        clear = rules.ivy_clearance

        near = {"door": rules.ivy_to_openings, "window": rules.ivy_to_openings, "shutter": rules.ivy_to_openings,
                "pipe": rules.gap, "ivy": rules.gap}

        def one_house(centre, half):
            return all(abs(joint - centre) >= half + rules.gap for joint in facade.joints)

        for end, inward in ((facade.start, 1), (facade.end, -1)):
            half = sizes[("ivy", IVY_CORNER)]
            centre = end + inward * (half + 0.05)
            if rng.random() < rules.ivy and wall.free(centre - half, centre + half, clear, gaps=near) and one_house(centre, half):
                wall.take(centre - half, centre + half, "ivy")
                placements.append(Placement("ivy", "ivy", IVY_CORNER, facade.name, GROUND, centre))
        position = facade.start
        while position < facade.end:
            variant = rng.choice(IVY)
            half = sizes[("ivy", variant)]
            centre = position + half + rules.ivy_to_openings
            if centre + half > facade.end:
                break
            if wall.free(centre - half, centre + half, clear, gaps=near) and one_house(centre, half) and rng.random() < rules.ivy:
                wall.take(centre - half, centre + half, "ivy")
                placements.append(Placement("ivy", "ivy", variant, facade.name, GROUND, centre))
                position = centre + half
            else:
                position += 0.25

    # Weeds at the walls' feet and along the kerbs, where nobody treads and nothing stands.
    for facade in facades:
        foot = walls[facade.name][FOOT]
        length = facade.end - facade.start
        lines = [0.12] + ([facade.kerb] if facade.kerb is not None else [])
        for offset in lines:
            for _ in range(int(length * rules.weeds / len(lines) + 0.5)):
                centre = rng.uniform(facade.start + 0.3, facade.end - 0.3)
                variant = rng.choice(WEEDS)
                half = sizes[("weeds", variant)]
                if offset == 0.12 and not foot.free(centre - half, centre + half):
                    continue
                if offset != 0.12 and not all(lo > centre + half or hi < centre - half
                                              for lo, hi, what in foot.taken if what == "doorway"):
                    continue
                placements.append(Placement("weeds", "weeds", variant, facade.name, FOOT, round(centre, 3), offset=offset))
    return placements
