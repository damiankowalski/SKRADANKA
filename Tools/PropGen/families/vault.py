"""Barrel vaults: a half-round stone shell between two walls, for the catacombs and the church's side aisles,
optionally with transverse ribs of dressed, bevelled voussoirs under it. Built in Blender (ENGINE = "blender"). The
vault runs along Z (pieces line up end to end); its springing, where it sits on the walls, is at the pivot's height,
so the pivot goes on the wall tops in the middle of the span. The stone is unrolled around the curve (U along the
arc, V along the vault), so its courses run on over the crown."""

import math

FAMILY = "vault"
BUDGET = "big"
ENGINE = "blender"
VARIANTS = {
    "barrel": {"span": 3.0, "length": 2.0, "ribs": 0, "material": "stone_dark"},
    "barrel_ribbed": {"span": 3.0, "length": 4.0, "ribs": 1, "material": "stone_dark"},
    "crypt": {"span": 2.4, "length": 2.0, "ribs": 0, "material": "stone"},
}

SHELL = 0.3          # the shell's thickness
RIB = (0.16, 0.32)   # a rib's depth under the intrados, its width along the vault
RIB_STONES = 9
BEVEL = 0.02
SEGMENTS = (24, 12, 6)


def arc(radius, segments):
    """Angles from the left springing (pi) over the crown to the right one (0), and the points at `radius`."""
    angles = [math.pi * (1 - s / segments) for s in range(segments + 1)]
    return angles, [(radius * math.cos(a), radius * math.sin(a)) for a in angles]


def build(kit, span, length, ribs, material):
    r, outer, l = span / 2, span / 2 + SHELL, length / 2
    for lod, segments in enumerate(SEGMENTS):
        _, inner_ring = arc(r, segments)
        _, outer_ring = arc(outer, segments)
        lods = (lod,)
        # Intrados (facing the axis) and extrados, each unrolled around the curve.
        kit.surface([[(x, y, z) for x, y in inner_ring] for z in (-l, l)], material, lods, "intrados", uv=("arc", 0, 0, r))
        kit.surface([[(x, y, z) for x, y in reversed(outer_ring)] for z in (-l, l)], material, lods, "extrados",
                    uv=("arc", 0, 0, outer))
        # The ends: the shell's section, flat.
        for z, ring_order in ((l, 1), (-l, -1)):
            rows = [[(x, y, z) for x, y in inner_ring[::ring_order]], [(x, y, z) for x, y in outer_ring[::ring_order]]]
            kit.surface(rows, material, lods, "end", smooth=False)
        # Where it sits on the walls.
        for x0, x1 in ((-outer, -r), (r, outer)):
            kit.surface([[(x0, 0, -l), (x1, 0, -l)], [(x0, 0, l), (x1, 0, l)]], material, lods, "bed", smooth=False)
    # Transverse ribs: dressed voussoirs under the shell, spaced evenly along the vault.
    for n in range(ribs):
        z = -l + length * (n + 0.5) / ribs
        angles, _ = arc(1.0, RIB_STONES)
        for a0, a1 in zip(angles, angles[1:]):
            low, high = r - RIB[0], r + 0.02
            block = [(low * math.cos(a1), low * math.sin(a1)), (high * math.cos(a1), high * math.sin(a1)),
                     (high * math.cos(a0), high * math.sin(a0)), (low * math.cos(a0), low * math.sin(a0))]
            kit.prism(block, RIB[1], "dressed", at=(0, 0, z), bevel=BEVEL, lods=(0, 1), name="rib")
    # Collision: the shell in boxes, one per eighth of the half-turn.
    angles, _ = arc(1.0, 8)
    for a0, a1 in zip(angles, angles[1:]):
        xs = [rad * math.cos(a) for rad in (r, outer) for a in (a0, a1)]
        ys = [rad * math.sin(a) for rad in (r, outer) for a in (a0, a1)]
        kit.collide(((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, 0),
                    ((max(xs) - min(xs)) / 2, (max(ys) - min(ys)) / 2, l))
