"""The facade dressing kit's rules (Tools/PropGen/propgen/facade.py), on made-up fronts. Standard library only (run by
CTest as Tools.PropGen)."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from propgen.facade import FOOT, GROUND, UPPER, Facade, Fixture, Opening, Rules, dress  # noqa: E402

SIZES = {
    ("shutter", "ground_open"): 0.88, ("shutter", "ground_closed"): 0.45,
    ("shutter", "upper_open"): 0.98, ("shutter", "upper_closed"): 0.5, ("shutter", "upper_hanging"): 1.0,
    ("ivy", "patch"): 1.05, ("ivy", "tall"): 1.0, ("ivy", "corner"): 0.85,
    ("planter", "pot"): 0.26, ("planter", "tub"): 0.38, ("planter", "window_box"): 0.44,
    ("weeds", "tuft"): 0.17, ("weeds", "tuft_dry"): 0.2,
}


def row(lit=()):
    """Two fronts of eight 4 m bays: doors and windows by turns (two bays plain), upper windows, a lantern, crates at the
    foot, joints every 4 m."""
    facades = []
    for name in ("W", "E"):
        openings, fixtures = [], []
        for bay in range(8):
            centre = bay * 4.0 + 2.0
            if bay not in (4, 7):  # plain stone in two bays (where ivy may grow)
                openings.append(Opening("door" if bay % 3 == 0 else "window", GROUND, centre, 1.4 if bay % 3 == 0 else 0.8))
            if bay % 2 == 0:
                openings.append(Opening("window", UPPER, centre, 0.9, lit=(name, bay) in lit))
        fixtures.append(Fixture(GROUND, 9.0, 0.3, "lantern"))
        fixtures.append(Fixture(FOOT, 21.0, 0.6, "crates"))
        facades.append(Facade(name, 0.0, 32.0, openings, fixtures, joints=[4.0 * n for n in range(1, 8)], kerb=1.07))
    return facades


def extent(placement):
    if placement.kind == "pipe":
        return 0.06
    family = placement.family if placement.kind != "window_box" else "planter"
    return SIZES[(family, placement.variant)]


class FacadeKitTest(unittest.TestCase):

    def test_the_same_plan_dresses_the_same_way_and_another_seed_otherwise(self):
        a = dress(row(), Rules(seed=3), SIZES)
        self.assertEqual(a, dress(row(), Rules(seed=3), SIZES))
        self.assertNotEqual(a, dress(row(), Rules(seed=4), SIZES))
        self.assertTrue({p.kind for p in a} >= {"shutter", "planter", "ivy", "pipe", "weeds"})

    def test_pieces_on_a_wall_never_overlap_each_other_or_an_opening_but_their_own(self):
        for seed in range(20):
            facades = row()
            placements = dress(facades, Rules(seed=seed), SIZES)
            for facade in facades:
                for storey in (GROUND, UPPER):
                    walls = [p for p in placements if p.facade == facade.name and p.storey == storey
                             and p.kind in ("shutter", "ivy", "pipe")]
                    for i, p in enumerate(walls):
                        for q in walls[i + 1:]:
                            self.assertGreaterEqual(abs(p.along - q.along), extent(p) + extent(q) - 1e-6, (seed, p, q))
                        for o in facade.openings:
                            if o.storey != storey or p.opening == o:
                                continue
                            self.assertGreaterEqual(abs(p.along - o.centre), extent(p) + o.width / 2 - 1e-6, (seed, p, o))
                        for f in facade.fixtures:
                            if f.storey == storey:
                                self.assertGreaterEqual(abs(p.along - f.centre), extent(p) + f.half - 1e-6, (seed, p, f))

    def test_ivy_keeps_clear_of_lanterns_and_openings(self):
        for seed in range(20):
            facades = row()
            for p in dress(facades, Rules(seed=seed, ivy=1.0), SIZES):
                if p.kind != "ivy":
                    continue
                facade = next(f for f in facades if f.name == p.facade)
                for o in facade.openings:
                    if o.storey == GROUND:
                        self.assertGreaterEqual(abs(p.along - o.centre), extent(p) + o.width / 2 + 0.25 - 1e-6)
                lantern = facade.fixtures[0]
                self.assertGreaterEqual(abs(p.along - lantern.centre), extent(p) + lantern.half + 0.6 - 1e-6)
                for joint in facade.joints:  # on one house
                    self.assertGreater(abs(p.along - joint), extent(p), (seed, p, joint))

    def test_a_lit_window_is_never_shut_and_only_one_shutter_hangs(self):
        lit = {(name, bay) for name in ("W", "E") for bay in (0, 2, 4, 6)}
        for seed in range(30):
            placements = dress(row(lit), Rules(seed=seed, shutters=1.0, closed=0.9), SIZES)
            for p in placements:
                if p.kind == "shutter" and p.opening.lit:
                    self.assertTrue(p.variant.endswith("_open"), p)
            self.assertLessEqual(sum(p.variant.endswith("_hanging") for p in placements), 1)
            self.assertFalse(any(p.variant == "ground_hanging" for p in placements))  # not in SIZES: never
            shut = [p for p in placements if p.kind == "shutter" and p.variant.endswith("_closed")]
            self.assertTrue(all(not p.opening.lit for p in shut))

    def test_nothing_stands_before_a_door_and_plants_stand_beside_it(self):
        for seed in range(20):
            facades = row()
            placements = dress(facades, Rules(seed=seed, door_plants=1.0, weeds=2.0), SIZES)
            for facade in facades:
                doors = [o for o in facade.openings if o.kind == "door"]
                for p in placements:
                    if p.facade != facade.name or p.storey != FOOT:
                        continue
                    for door in doors:
                        self.assertGreaterEqual(abs(p.along - door.centre), door.width / 2 + extent(p) + 0.2 - 1e-6, (seed, p))
                plants = [p for p in placements if p.facade == facade.name and p.kind == "planter"]
                self.assertTrue(plants)
                for plant in plants:  # within a metre of a door's edge
                    self.assertTrue(any(abs(plant.along - d.centre) - d.width / 2 < 1.0 for d in doors), plant)
                    self.assertTrue(all(abs(plant.along - 21.0) >= 0.6 + extent(plant) for _ in [0]), plant)  # the crates

    def test_window_boxes_only_under_ground_floor_windows(self):
        for p in dress(row(), Rules(seed=5, window_boxes=1.0), SIZES):
            if p.kind == "window_box":
                self.assertEqual((p.opening.kind, p.opening.storey), ("window", GROUND))


if __name__ == "__main__":
    unittest.main()
