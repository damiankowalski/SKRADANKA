"""The crypt's stonework up close (docs/Grafika-krypta.md, stage 1): the catacombs' crypt and north passage, the crypt's
column and its sarcophagus again, with stones that stand out of their joints and edges that catch the light. Built in
Blender from the same plan as `catacomb`, `column` and `tomb` (families/catacomb.py), whose files stay: catacomb_crypt_lod1
is still the vault's collider.

The walls, vaults and floors are displaced by their own height maps (propgen/relief.py), always into the stone, so what
bodies meet, the level's plain boxes, lies on the stones' faces. The arches are single bevelled stones. LOD0 is dense
("masonry" in config.json's budgets): only for places the player stands in."""

import math

FAMILY = "masonry"
BUDGET = "masonry"
SHARED = True  # smooth, dense meshes: equal corners stored once (propgen/glb.py)
ENGINE = "blender"
KIT = ("relief.py", "../families/catacomb.py", "../families/tomb.py")
PIVOT = "floor"
VARIANTS = {"crypt": {"place": "crypt"}, "north": {"place": "north"}, "column": {"place": "column"}, "sarcophagus": {"place": "sarcophagus"}}

STEP = 0.022    # metres between samples
BEHIND = 0.03   # how far a surface runs on behind the one it meets
WALL, FLOOR, VAULT, SHAFT = 0.028, 0.018, 0.024, 0.03  # the relief's depth in metres


def build(kit, place):
    {"crypt": crypt, "north": north, "column": column, "sarcophagus": sarcophagus}[place](kit)


def build_tools():
    import numpy as np
    from families import catacomb
    from propgen import relief
    return np, catacomb, relief


def count(length):
    return max(2, int(math.ceil(length / STEP)) + 1)


class Works:
    """Sheets of masonry in the plan's coordinates, moved to the piece's pivot."""

    def __init__(self, kit, place, stone, depths=(WALL, FLOOR, VAULT)):
        self.np, self.plan, relief = build_tools()
        self.kit, self.at = kit, self.plan.origin(place)
        self.walls, self.floors, self.vaults = (relief.Relief(kit, m, d) for m, d in zip((stone, "flags", stone), depths))
        self.smooth = relief.smooth

    def put(self, x, y, z):
        np = self.np
        x, y, z = np.broadcast_arrays(x, y, z)
        return np.stack([x - self.at[0], y, z - self.at[1]], -1).astype(float)

    def floor(self, rect, open_sides=()):
        """`open_sides`: (axis, line) where another piece's floor goes on, flat."""
        np = self.np
        x0, z0, x1, z1 = rect
        x = np.linspace(x0 - BEHIND, x1 + BEHIND, count(x1 - x0))[None, :]
        z = np.linspace(z0 - BEHIND, z1 + BEHIND, count(z1 - z0))[:, None]
        x, z = np.broadcast_arrays(x, z)
        fade = np.ones(x.shape)
        for axis, line in open_sides:
            fade = fade * self.smooth(np.abs((x if axis == "x" else z) - line) / 0.12)
        out = (x < x0 - 1e-6) | (x > x1 + 1e-6) | (z < z0 - 1e-6) | (z > z1 + 1e-6)
        self.floors.sheet(self.put(x, 0.0, z), np.array([0.0, 1.0, 0.0]) * np.ones(x.shape + (1,)), np.stack([x, z], -1), fade,
                          np.where(out, 0.02, 0.0))

    def wall(self, axis, line, a, b, facing, low, high, edges=(), over=None, ends=(True, True)):
        """An upright face on `line`, from low(s) to high(s). `edges`: the s where it ends in the open (a jamb);
        `over`: an opening's top as a function of s under this stretch, whose edge is open too; `ends`: whether each end
        meets another wall and runs on behind it."""
        np = self.np
        a, b = a - (BEHIND if ends[0] else 0), b + (BEHIND if ends[1] else 0)
        s = np.linspace(a, b, count(b - a))
        bottom = np.array([low(v) for v in s])
        top = np.array([high(min(max(v, a + 0.031), b - 0.031)) for v in s])
        t = np.linspace(0, 1, count(float((top - bottom).max())))[:, None]
        y = bottom + (top - bottom) * t
        s = np.broadcast_to(s, y.shape)
        fade = np.ones(y.shape)
        for edge in edges:
            fade = fade * self.smooth(np.abs(s - edge) / 0.07)
        if over:
            fade = fade * self.smooth((y - bottom) / 0.07)
        points = self.put(line, y, s) if axis == "x" else self.put(s, y, line)
        normal = np.array([facing, 0, 0] if axis == "x" else [0, 0, facing], dtype=float) * np.ones(y.shape + (1,))
        self.walls.sheet(points, normal, np.stack([s, y], -1), fade)

    def pierced(self, axis, line, a, b, facing, high, holes, base=-BEHIND, ends=(True, True)):
        """A wall with arched ways through it: `holes` [(middle, half, spring, rise)]."""
        cuts = [a]
        for middle, half, _, _ in holes:
            cuts += [middle - half, middle + half]
        cuts.append(b)
        for n in range(0, len(cuts), 2):  # between the ways
            if cuts[n + 1] - cuts[n] > 0.02:
                self.wall(axis, line, cuts[n], cuts[n + 1], facing, lambda s: base, high,
                          [cuts[k] for k in (n, n + 1) if 0 < k < len(cuts) - 1],
                          ends=(n == 0 and ends[0], n + 1 == len(cuts) - 1 and ends[1]))
        for middle, half, spring, rise in holes:  # over them
            top = self.plan.arc
            self.wall(axis, line, middle - half, middle + half, facing,
                      lambda s: top(max(-1.0, min(1.0, (s - middle) / half)), spring, rise), high, over=True, ends=(False, False))

    def barrel(self, axis, low, high, a, b, spring, rise, open_ends=()):
        np = self.np
        turn = np.linspace(0, math.pi, count(math.pi * (high - low) / 2))
        middle, half = (low + high) / 2, (high - low) / 2
        c, y = middle - half * np.cos(turn), spring + rise * np.sin(turn)
        v = spring + np.concatenate([[0], np.cumsum(np.hypot(np.diff(c), np.diff(y)))])
        s = np.linspace(a, b, count(b - a))[:, None] * np.ones((1, len(turn)))
        n = np.stack([np.cos(turn) / half, -np.sin(turn) / rise], -1)
        n = n / np.linalg.norm(n, axis=1)[:, None]
        zero = np.zeros(len(turn))
        n = np.stack([n[:, 0], n[:, 1], zero] if axis == "z" else [zero, n[:, 1], n[:, 0]], -1) * np.ones(s.shape + (1,))
        c, y, v = (np.broadcast_to(q, s.shape) for q in (c, y, v))
        fade = self.smooth((y - spring) / 0.05)
        for end in open_ends:
            fade = fade * self.smooth(np.abs(s - end) / 0.07)
        self.vaults.sheet(self.put(c, y, s) if axis == "z" else self.put(s, y, c), n, np.stack([s, v], -1), fade)

    def groin(self, rect, spring, rise):
        """The crypt's bays: four webs, each the higher of the two vaults there, meeting on the diagonals."""
        np = self.np
        x0, z0, x1, z1 = rect
        mx, mz, hx, hz = (x0 + x1) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (z1 - z0) / 2
        for over_x in (True, False):
            across, along = (hx, hz) if over_x else (hz, hx)
            for side in (-1, 1):
                w = np.linspace(0, 1 + BEHIND / along, count(along))[:, None]
                turn = np.linspace(-math.pi / 2, math.pi / 2, count(2.3 * across))[None, :]
                u = np.sin(turn) * np.minimum(w, 1.0)
                w = np.broadcast_to(w, u.shape)
                rootless = np.sqrt(np.maximum(0.0, 1 - u * u))
                y = spring + rise * rootless
                n = np.stack([-u / across, -np.maximum(0.02, rootless) / rise], -1)
                n = n / np.linalg.norm(n, axis=-1)[..., None]
                zero = np.zeros(u.shape)
                fade = self.smooth((np.minimum(w, 1.0) - np.abs(u)) * across / 0.05)
                fade = fade * self.smooth((y - spring) / 0.05)
                length = spring + np.arcsin(np.clip(u, -1, 1)) * across
                if over_x:
                    points, normal = self.put(mx + hx * u, y, mz + hz * w * side), np.stack([n[..., 0], n[..., 1], zero], -1)
                    uv = np.stack([mz + hz * w * side, length], -1)
                else:
                    points, normal = self.put(mx + hx * w * side, y, mz + hz * u), np.stack([zero, n[..., 1], n[..., 0]], -1)
                    uv = np.stack([mx + hx * w * side, length], -1)
                self.vaults.sheet(points, normal, uv, fade)

    def rib(self, axis, at, low, high, spring, rise, width=0.3, depth=0.09, stones=11, posts=True):
        """A dressed arch of single stones with bevelled edges, on two shallow pilasters."""
        middle, half = (low + high) / 2, (high - low) / 2
        turned = (0, 0, 0) if axis == "z" else (0, 90, 0)

        def place(c, y, s):
            x, z = (c, s) if axis == "z" else (s, c)
            return (x - self.at[0], y, z - self.at[1])

        for k in range(stones):
            a0, a1 = (math.pi * (1 - (k + e) / stones) for e in (0.006, 0.994))
            outer = [(half * math.cos(a), spring + rise * math.sin(a)) for a in (a0, a1)]
            inner = [((half - depth) * math.cos(a), spring + (rise - depth) * math.sin(a)) for a in (a0, a1)]
            up = 0.03  # into the vault, whose joints are hollow now
            outer = [(c * (1 + up / half), y + up) for c, y in outer]
            polygon = [inner[0], inner[1], outer[1], outer[0]]
            if axis == "x":
                polygon = [(-c, y) for c, y in reversed(polygon)]
            self.kit.prism(polygon, width, "dressed_grey", rotate=turned, at=place(middle, 0, at), bevel=0.014, name="rib")
        if posts:
            for side, c in ((1, low), (-1, high)):
                courses = [(0.0, 0.22, 0.03), (0.22, 0.22 + (spring - 0.34) / 2, 0.0), (0.22 + (spring - 0.34) / 2, spring - 0.12, 0.0),
                           (spring - 0.12, spring, 0.025)]
                for y0, y1, out in courses:
                    deep = depth + out + 0.03
                    size = (deep, y1 - y0 - 0.002, width + 2 * out)
                    self.kit.block(place(c + side * (depth + out - deep / 2), (y0 + y1) / 2, at),
                                   size if axis == "z" else (size[2], size[1], size[0]), "dressed_grey", bevel=0.014, name="post")

    def niche(self, line, side, z, spring, rise):
        inner = self.plan.INNER
        z0, z1 = z + inner, z + 1 - inner
        back = line + side
        a, b = min(line, back), max(line, back)
        self.floor((a if side < 0 else line, z0, b if side > 0 else line, z1), [("x", line)])
        self.barrel("x", z0, z1, a, b, spring, rise, open_ends=(line,))
        for at, facing in ((z0, 1), (z1, -1)):
            self.wall("z", at, a, b, facing, lambda s: -BEHIND, lambda s: spring, [line], ends=(side < 0, side > 0))
        middle, half = (z0 + z1) / 2, (z1 - z0) / 2
        self.wall("x", back, z0, z1, -side, lambda s: -BEHIND,
                  lambda s: self.plan.arc(max(-1.0, min(1.0, (s - middle) / half)), spring, rise) + BEHIND)

    def finish(self, walls, floors, vaults):
        shares = (1.0, 0.4, 0.12)
        for relief, triangles, name in ((self.walls, walls, "wall"), (self.floors, floors, "floor"), (self.vaults, vaults, "vault")):
            relief.cut([int(triangles * share) for share in shares], name)


def crypt(kit):
    np, plan, _ = build_tools()
    works = Works(kit, "crypt", "crypt_stone")
    inner, bay, (spring, rise) = plan.INNER, plan.CRYPT_BAY, plan.CRYPT
    x0, z0, x1, z1 = -12 + inner, -8 + inner, -4 - inner, -inner
    bays_x, bays_z = [x0 + k * bay for k in range(4)], [z0 + k * bay for k in range(4)]
    for i in range(3):
        for k in range(3):
            works.groin((bays_x[i], bays_z[k], bays_x[i + 1], bays_z[k + 1]), spring, rise)
    works.floor((x0, z0, x1, z1), [("x", x0), ("x", x1)])

    def ceiling(bays):
        def height(s):
            k = min(2, max(0, int((s - bays[0]) / bay)))
            return plan.arc(max(-1.0, min(1.0, (s - bays[k] - bay / 2) / (bay / 2))), spring, rise) + BEHIND
        return height

    for axis, line, holes in (("x", x0, [(-4.75, 1.25 - inner) + plan.ENTRY]), ("x", x1, [(-4.0, 1 - inner, plan.SPRING, plan.RISE)]),
                              ("z", z0, [(-8.0, 1 - inner, plan.SPRING, plan.RISE)]), ("z", z1, [])):
        bays = bays_z if axis == "x" else bays_x
        works.pierced(axis, line, bays[0], bays[3], 1 if line in (x0, z0) else -1, ceiling(bays), holes)
    for axis, lines, bays in (("x", bays_x[1:3], bays_z), ("z", bays_z[1:3], bays_x)):
        for at in lines:
            for a, b in zip(bays, bays[1:]):
                works.rib(axis, at, a, b, spring, rise, width=0.26, depth=0.1, posts=False)
    works.finish(walls=7000, floors=3200, vaults=4300)
    kit.collide((0, 0, 0), (4, 0.01, 4))


def north(kit):
    np, plan, _ = build_tools()
    works = Works(kit, "north", "crypt_stone_dark")
    inner, (x0, z0, x1, z1) = plan.INNER, plan.PLAN["north"]["rect"]
    low, high, a, b = x0 + inner, x1 - inner, z0 - inner, z1 + inner
    works.barrel("z", low, high, a, b, plan.SPRING, plan.RISE, open_ends=(a, b))
    spring, rise = plan.NICHE
    holes = [(z + 0.5, 0.5 - inner, spring, rise) for z in plan.PLAN["north"]["niches"]]
    works.pierced("x", low, a, b, 1, lambda s: plan.SPRING, holes, ends=(False, False))
    works.pierced("x", high, a, b, -1, lambda s: plan.SPRING, [], ends=(False, False))
    for z in plan.PLAN["north"]["niches"]:
        works.niche(low, -1, z, spring, rise)
    works.floor((low, a, high, b), [("z", a)])
    for at in (-23.95, -18.5, -14.5, -10.6, -8.05):
        works.rib("z", at, low, high, plan.SPRING, plan.RISE)
    works.finish(walls=3400, floors=1700, vaults=2200)
    kit.collide((0, 0, 0), ((x1 - x0) / 2, 0.01, (z1 - z0) / 2))


def column(kit):
    """column_crypt's shape: its trim turned finer, its shaft of single stones."""
    np, _, relief = build_tools()
    r, height, plinth, abacus = 0.28, 2.4, (0.84, 0.25), (0.868, 0.16)
    base_top, capital_low = plinth[1] + 0.14, height - abacus[1] - 0.22
    kit.block((0, plinth[1] / 2, 0), (plinth[0], plinth[1], plinth[0]), "dressed_grey", bevel=0.022, name="plinth")
    kit.block((0, height - abacus[1] / 2, 0), (abacus[0], abacus[1], abacus[0]), "dressed_grey", bevel=0.022, name="abacus")
    for lod, segments in enumerate((40, 16, 8)):
        kit.lathe([(r * 1.32, plinth[1]), (r * 1.42, plinth[1] + 0.03), (r * 1.42, plinth[1] + 0.055), (r * 1.27, base_top - 0.045),
                   (r * 1.24, base_top - 0.03), (r * 1.13, base_top - 0.02), (r * 1.08, base_top + 0.01), (r * 0.9, base_top + 0.012)][:: 1 if lod < 2 else 7],
                  segments, "dressed_grey", (lod,), "base")
        kit.lathe([(r * 0.8, capital_low - 0.012), (r * 0.98, capital_low - 0.01), (r * 1.0, capital_low + 0.02), (r * 1.05, capital_low + 0.08),
                   (r * 1.18, capital_low + 0.15), (r * 1.4, height - abacus[1])][:: 1 if lod < 2 else 5], segments, "dressed_grey", (lod,), "capital")
    shaft = relief.Relief(kit, "crypt_stone", SHAFT)
    turn = np.linspace(0, 2 * math.pi, count(2 * math.pi * r * 1.5))[None, :]
    t = np.linspace(0, 1, count((capital_low - base_top) * 1.5))[:, None]
    radius = r * np.interp(t, (0.0, 0.33, 0.75, 1.0), (1.03, 1.05, 0.99, 0.93))
    y = np.broadcast_to(base_top + (capital_low - base_top) * t, (len(t), turn.shape[1]))
    normal = np.stack(np.broadcast_arrays(np.cos(turn), 0.0 * y, np.sin(turn)), -1)
    points = np.stack([radius * np.cos(turn), y, radius * np.sin(turn)], -1)
    # One repeat of the sheet round the shaft, so its stones close behind it.
    uv = np.stack([np.broadcast_to(turn / (2 * math.pi) * shaft.metres, y.shape), y], -1)
    shaft.sheet(points, normal, uv)
    shaft.cut([1700, 700, 200], "shaft")
    kit.collide((0, plinth[1] / 2, 0), (plinth[0] / 2, plinth[1] / 2, plinth[0] / 2))
    kit.collide((0, height / 2, 0), (r, height / 2, r))
    kit.collide((0, height - abacus[1] / 2, 0), (abacus[0] / 2, abacus[1] / 2, abacus[0] / 2))


class Bevelled:
    """families/tomb.py's prop, its boxes with their edges broken."""

    def __init__(self, kit):
        self.kit, self.collide = kit, kit.collide

    def box(self, centre, size, material, rotate=(0, 0, 0), lods=(0, 1, 2), name="box", aligned=False):
        self.kit.block(centre, size, material, rotate=rotate, bevel=min(0.016, min(size) * 0.3), lods=lods, name=name)


def sarcophagus(kit):
    from families import tomb
    tomb.sarcophagus(Bevelled(kit))
