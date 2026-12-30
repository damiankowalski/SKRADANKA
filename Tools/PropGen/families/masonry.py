"""The catacombs' stonework up close (docs/Grafika-krypta.md, stage 1, the crypt; then the passages, the ossuary and the
tunnel): the crypt's column and its sarcophagus too, with stones that stand out of their joints and edges that catch the light. Built in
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
KIT = ("relief.py", "shape.py", "../families/catacomb.py", "../families/tomb.py")
PIVOT = "floor"
VARIANTS = {name: {"place": name} for name in ("crypt", "north", "entry", "east", "link", "far", "ossuary", "tunnel", "column", "sarcophagus")}

STEP = 0.022    # metres between samples
BEHIND = 0.03   # how far a surface runs on behind the one it meets
LAP = 0.015     # how far a wall runs up behind the vault that starts from it
WALL, FLOOR, VAULT, SHAFT = 0.048, 0.03, 0.04, 0.05  # the relief's depth in metres


def build(kit, place):
    {"crypt": crypt, "north": north, "entry": entry, "east": east, "link": link, "far": far, "ossuary": ossuary, "tunnel": tunnel,
     "column": column, "sarcophagus": sarcophagus}[place](kit)


def build_tools():
    import numpy as np
    from families import catacomb
    from propgen import relief
    return np, catacomb, relief


def count(length, step=STEP):
    return max(2, int(math.ceil(length / step)) + 1)


class Works:
    """Sheets of masonry in the plan's coordinates, moved to the piece's pivot."""

    def __init__(self, kit, place, stone, depths=(WALL, FLOOR, VAULT), ground="flags", roof=None, behind=BEHIND):
        self.np, self.plan, relief = build_tools()
        self.kit, self.at, self.behind = kit, self.plan.origin(place), behind
        self.walls, self.floors, self.vaults = (relief.Relief(kit, m, d) for m, d in zip((stone, ground, roof or stone), depths))
        self.down = stone == "ossuary"  # skulls have an up: V runs down their wall
        self.smooth = relief.smooth

    def put(self, x, y, z):
        np = self.np
        x, y, z = np.broadcast_arrays(x, y, z)
        return np.stack([x - self.at[0], y, z - self.at[1]], -1).astype(float)

    def floor(self, rect, open_sides=()):
        """`open_sides`: (axis, line) where another piece's floor goes on, flat."""
        np = self.np
        x0, z0, x1, z1 = rect
        x = np.linspace(x0 - self.behind, x1 + self.behind, count(x1 - x0))[None, :]
        z = np.linspace(z0 - self.behind, z1 + self.behind, count(z1 - z0))[:, None]
        x, z = np.broadcast_arrays(x, z)
        fade = np.ones(x.shape)
        for axis, line in open_sides:
            fade = fade * self.smooth(np.abs((x if axis == "x" else z) - line) / 0.12)
        out = (x < x0 - 1e-6) | (x > x1 + 1e-6) | (z < z0 - 1e-6) | (z > z1 + 1e-6)
        self.floors.sheet(self.put(x, 0.0, z), np.array([0.0, 1.0, 0.0]) * np.ones(x.shape + (1,)), np.stack([x, z], -1), fade,
                          np.where(out, 0.02, 0.0))

    def wall(self, axis, line, a, b, facing, low, high, edges=(), over=None, ends=(True, True)):
        """An upright face on `line`, from low(s) to high(s). `edges`: (s, top) where it ends in the open, up to `top` (a jamb);
        `over`: an opening's top as a function of s under this stretch, whose edge is open too; `ends`: whether each end
        meets another wall and runs on behind it."""
        np = self.np
        a, b = a - (self.behind if ends[0] else 0), b + (self.behind if ends[1] else 0)
        s = np.linspace(a, b, count(b - a))
        bottom = np.array([low(v) for v in s])
        top = np.array([high(min(max(v, a + self.behind + 0.001), b - self.behind - 0.001)) for v in s])
        t = np.linspace(0, 1, count(float((top - bottom).max())))[:, None]
        y = bottom + (top - bottom) * t
        s = np.broadcast_to(s, y.shape)
        fade = np.ones(y.shape)
        for edge, open_to in edges:
            fade = fade * np.maximum(self.smooth(np.abs(s - edge) / 0.07), self.smooth((y - open_to) / 0.07))
        if over:
            fade = fade * self.smooth((y - bottom) / 0.07)
        points = self.put(line, y, s) if axis == "x" else self.put(s, y, line)
        normal = np.array([facing, 0, 0] if axis == "x" else [0, 0, facing], dtype=float) * np.ones(y.shape + (1,))
        self.walls.sheet(points, normal, np.stack([s, -y if self.down else y], -1), fade)

    def pierced(self, axis, line, a, b, facing, high, holes, ends=(True, True)):
        """A wall with arched ways through it: `holes` [(middle, half, spring, rise)]."""
        base, cuts, tops = -BEHIND, [a], [0.0]
        for middle, half, spring, _ in holes:
            cuts += [middle - half, middle + half]
            tops += [spring, spring]
        cuts.append(b)
        for n in range(0, len(cuts), 2):  # between the ways
            if cuts[n + 1] - cuts[n] > 0.02:
                self.wall(axis, line, cuts[n], cuts[n + 1], facing, lambda s: base, high,
                          [(cuts[k], tops[k]) for k in (n, n + 1) if 0 < k < len(cuts) - 1],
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
        fade = np.ones(y.shape)  # it starts upright, with the wall's own stones
        for end in open_ends:
            fade = fade * self.smooth(np.abs(s - end) / 0.07)
        self.vaults.sheet(self.put(c, y, s) if axis == "z" else self.put(s, y, c), n, np.stack([s, v], -1), fade)

    def groin(self, rect, spring, rise, step=STEP, open_edges=False, behind=BEHIND):
        """The crypt's bays: four webs, each the higher of the two vaults there, meeting on the diagonals. `open_edges`: its
        relief ends at its sides, where a passage's vault goes on; `behind`: how far it runs on behind the walls."""
        np = self.np
        x0, z0, x1, z1 = rect
        mx, mz, hx, hz = (x0 + x1) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (z1 - z0) / 2
        for over_x in (True, False):
            across, along = (hx, hz) if over_x else (hz, hx)
            for side in (-1, 1):
                w = np.linspace(0, 1 + (0 if open_edges else behind / along), count(along, step))[:, None]
                turn = np.linspace(-math.pi / 2, math.pi / 2, count(2.3 * across, step))[None, :]
                u = np.sin(turn) * np.minimum(w, 1.0)
                w = np.broadcast_to(w, u.shape)
                rootless = np.sqrt(np.maximum(0.0, 1 - u * u))
                y = spring + rise * rootless
                n = np.stack([-u / across, -np.maximum(0.02, rootless) / rise], -1)
                n = n / np.linalg.norm(n, axis=-1)[..., None]
                zero = np.zeros(u.shape)
                fade = self.smooth((np.minimum(w, 1.0) - np.abs(u)) * across / 0.05)
                fade = fade * self.smooth((y - spring) / 0.05)
                if open_edges:
                    fade = fade * self.smooth((1 - np.minimum(w, 1.0)) * along / 0.07)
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
            self.wall("z", at, a, b, facing, lambda s: -BEHIND, lambda s: spring + LAP, [(line, spring)], ends=(side < 0, side > 0))
        middle, half = (z0 + z1) / 2, (z1 - z0) / 2
        self.wall("x", back, z0, z1, -side, lambda s: -BEHIND,
                  lambda s: self.plan.arc(max(-1.0, min(1.0, (s - middle) / half)), spring, rise) + self.behind)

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
    works.finish(walls=8500, floors=4000, vaults=5000)
    kit.collide((0, 0, 0), (4, 0.01, 4))


def north(kit):
    np, plan, _ = build_tools()
    works = Works(kit, "north", "crypt_stone_dark")
    inner, (x0, z0, x1, z1) = plan.INNER, plan.PLAN["north"]["rect"]
    low, high, a, b = x0 + inner, x1 - inner, z0 - inner, z1 + inner
    works.barrel("z", low, high, a, b, plan.SPRING, plan.RISE, open_ends=(a, b))
    spring, rise = plan.NICHE
    holes = [(z + 0.5, 0.5 - inner, spring, rise) for z in plan.PLAN["north"]["niches"]]
    works.pierced("x", low, a, b, 1, lambda s: plan.SPRING + LAP, holes, ends=(False, False))
    works.pierced("x", high, a, b, -1, lambda s: plan.SPRING + LAP, [], ends=(False, False))
    for z in plan.PLAN["north"]["niches"]:
        works.niche(low, -1, z, spring, rise)
    works.floor((low, a, high, b), [("z", a)])
    for at in (-23.95, -18.5, -14.5, -10.6, -8.05):
        works.rib("z", at, low, high, plan.SPRING, plan.RISE)
    works.finish(walls=4200, floors=2100, vaults=2600)
    kit.collide((0, 0, 0), ((x1 - x0) / 2, 0.01, (z1 - z0) / 2))


def passage(kit, place, axis, stone, ends, ribs, joint=None, closed=(), triangles=(4200, 2100, 2600)):
    """A barrel-vaulted passage along `axis` between `ends`, with its niches and one groined joint (from, to) whose `closed`
    sides [(axis, line, facing)] have walls. The relief ends where another piece goes on."""
    np, plan, _ = build_tools()
    works = Works(kit, place, stone, behind=0.06)
    inner, piece = plan.INNER, plan.PLAN[place]
    x0, z0, x1, z1 = piece["rect"]
    low, high = (x0 + inner, x1 - inner) if axis == "z" else (z0 + inner, z1 - inner)
    across = "x" if axis == "z" else "z"
    spring, rise = plan.NICHE
    cuts = [ends[0], *(joint or ()), ends[1]]
    for a, b in zip(cuts[::2], cuts[1::2]):
        if b - a < 0.01:
            continue
        works.barrel(axis, low, high, a, b, plan.SPRING, plan.RISE, open_ends=(a, b))
        for line, side in ((low, -1), (high, 1)):
            niches = [z for z in piece.get("niches", ()) if side == piece["side"] and a <= z <= b]
            works.pierced(across, line, a, b, -side, lambda s: plan.SPRING + LAP, [(z + 0.5, 0.5 - inner, spring, rise) for z in niches],
                          ends=(False, False))
            for z in niches:
                works.niche(line, side, z, spring, rise)
    if joint:
        works.groin((low, joint[0], high, joint[1]) if axis == "z" else (joint[0], low, joint[1], high), plan.SPRING, plan.RISE, open_edges=True)
        for side_axis, line, facing in closed:
            a, b = joint if side_axis == across else (low, high)
            works.wall(side_axis, line, a, b, facing, lambda s: -BEHIND,
                       lambda s: plan.arc(max(-1.0, min(1.0, (2 * s - a - b) / (b - a))), plan.SPRING, plan.RISE) + works.behind)
    rect = (low, ends[0], high, ends[1]) if axis == "z" else (ends[0], low, ends[1], high)
    works.floor(rect, [(axis, end) for end in ends])
    for at in ribs:
        works.rib(axis, at, low, high, plan.SPRING, plan.RISE)
    works.finish(*triangles)
    kit.collide((0, 0, 0), ((x1 - x0) / 2, 0.01, (z1 - z0) / 2))


def east(kit):
    passage(kit, "east", "x", "crypt_stone_dark", (-4.15, 10.0), (-3.95, -0.6, 2.75, 5.95, 8.05, 9.9), joint=(6.15, 7.85),
            closed=[("z", -3.15, -1)], triangles=(3600, 1900, 2300))


def link(kit):
    passage(kit, "link", "x", "stone_mossy", (-2.15, 6.15), (-1.95, 0.7, 3.35, 5.95), triangles=(2600, 1200, 1500))


def far(kit):
    passage(kit, "far", "z", "stone_mossy", (-28.85, -4.85), (-26.95, -21.0, -15.0, -9.6, -5.05), joint=(-28.85, -27.15),
            closed=[("z", -28.85, 1), ("x", 7.85, -1)], triangles=(5600, 2800, 3300))


def entry(kit):
    """The way in from the city, under its own lower vault."""
    np, plan, _ = build_tools()
    works = Works(kit, "entry", "crypt_stone", behind=0.06)
    inner, (spring, rise) = plan.INNER, plan.ENTRY
    x0, x1, z0, z1 = -18 + inner, -12 + inner, -6 + inner, -3.5 - inner
    works.barrel("x", z0, z1, x0, x1, spring, rise, open_ends=(x1,))
    for line, facing in ((z0, 1), (z1, -1)):
        works.wall("z", line, x0, x1, facing, lambda s: -BEHIND, lambda s: spring + LAP, [(x1, spring)], ends=(True, False))
    works.wall("x", x0, z0, z1, 1, lambda s: -BEHIND,
               lambda s: plan.arc(max(-1.0, min(1.0, (2 * s - z0 - z1) / (z1 - z0))), spring, rise) + works.behind)
    works.floor((x0, z0, x1, z1), [("x", x1)])
    for at in (-16.2, -14.1, -12.0):
        works.rib("x", at, z0, z1, spring, rise)
    works.finish(walls=2200, floors=1100, vaults=1300)
    kit.collide((0, 0, 0), (3, 0.01, 1.25))


def ossuary(kit):
    """Its walls are skulls and long bones, standing out of the dark between them as the stones do elsewhere."""
    np, plan, _ = build_tools()
    works = Works(kit, "ossuary", "ossuary", depths=(0.075, FLOOR, VAULT), roof="crypt_stone", behind=0.12)
    inner, (spring, rise) = plan.INNER, plan.OSSUARY
    x0, z0, x1, z1 = -12 + inner, -32 + inner, -2 - inner, -24 - inner
    works.groin((x0, z0, x1, z1), spring, rise, step=0.04, behind=works.behind)
    works.floor((x0, z0, x1, z1), [("x", x1), ("z", z1)])
    way = (1 - inner, plan.SPRING, plan.RISE)
    for axis, line, facing, a, b, holes in (("x", x0, 1, z0, z1, []), ("x", x1, -1, z0, z1, [(-28.0,) + way]),
                                            ("z", z0, 1, x0, x1, []), ("z", z1, -1, x0, x1, [(-8.0,) + way])):
        works.pierced(axis, line, a, b, facing,
                      lambda s, a=a, b=b: plan.arc(max(-1.0, min(1.0, (2 * s - a - b) / (b - a))), spring, rise) + works.behind, holes)
    works.finish(walls=17000, floors=3200, vaults=4200)
    kit.collide((0, 0, 0), (5, 0.01, 4))


ROCK, STONES = 0.09, 0.045  # the tunnel's relief and its rough shape's sampling, metres


def tunnel(kit):
    """Rough rock (catacomb.tunnel's shape, a few centimetres round the level's boxes) with its cracks cut into it, its east
    half open to the sky; worn steps out."""
    from propgen import shape
    np, plan, _ = build_tools()
    works = Works(kit, "tunnel", "rock", depths=(ROCK, 0.035, ROCK), ground="earth")
    inner, mouth, ground = plan.INNER, plan.TUNNEL_MOUTH, plan.GROUND
    x0, x1, z0, z1 = 10.0, 22.0, -5 + inner, -3 - inner
    middle, half, wall = (z0 + z1) / 2, (z1 - z0) / 2, 2.0

    def rough(x, y, z):
        value = 0.5 + 0.5 * shape.noise((x * 1.1, y * 1.3, z * 1.3 + 7), 3) + 0.35 * shape.noise((x * 3.1, y * 3.3, z * 3), 5)
        return max(-0.03, 0.17 * value)

    def section(x, d):
        """The rock `d` metres round the section, from the floor over the roof to the other side's floor."""
        if d < wall:
            z, y, out = z0, d, (0, -1)
        elif d < wall + 2 * half:
            u = (d - wall) / half - 1
            z, y, out = middle + half * u, wall + 0.75 * math.sqrt(max(0.0, 1 - u * u)), (0.75, 0.3 * u)
        else:
            z, y, out = z1, 2 * wall + 2 * half - d, (0, 1)
        push = rough(x, y, z) * min(1.0, (x - x0) / 0.8 + 0.05)  # flush with the passage where it starts
        return (x, max(-BEHIND, y + out[0] * push), z + out[1] * push)

    def lay(rows, inside, uv, fade):
        """A sheet through a grid of points, facing the line `inside` (y, z), pushed in by the rock's own heights."""
        points = np.array(rows)
        normal = np.cross(np.gradient(points, axis=0), np.gradient(points, axis=1))
        normal /= np.maximum(np.linalg.norm(normal, axis=-1), 1e-9)[..., None]
        towards = np.array([0.0, inside[0], inside[1]]) - points * np.array([0.0, 1.0, 1.0])
        normal *= np.where(np.sum(normal * towards, -1) < 0, -1.0, 1.0)[..., None]
        works.walls.sheet(points - np.array([works.at[0], 0.0, works.at[1]]), normal, uv, fade)

    total = 2 * wall + 2 * half
    xs, ds = np.linspace(x0, mouth, count(mouth - x0, STONES)), np.linspace(-BEHIND, total + BEHIND, count(total, STONES))
    grid_x, grid_d = np.meshgrid(xs, ds, indexing="ij")
    ends = works.smooth((grid_x - x0) / 0.15) * works.smooth((mouth - grid_x) / 0.1)
    lay([[section(x, d) for d in ds] for x in xs], (1.4, middle), np.stack([grid_x, grid_d], -1), ends)

    # The open stretch: up to the ground above, whose cut edge stays behind the rock there.
    xs, ys = np.linspace(mouth, x1, count(x1 - mouth, STONES)), np.linspace(-BEHIND, ground, count(ground, STONES))
    grid_x, grid_y = np.meshgrid(xs, ys, indexing="ij")
    for line, sign in ((z0, -1), (z1, 1)):
        def side(x, y):
            push = rough(x, y, line)
            above = -0.012 - 0.03 * max(0.0, push / 0.17)
            t = min(1.0, max(0.0, (y - 2.2) / 0.4))
            return (x, y, line + sign * (push * (1 - t) + above * t))
        fade = works.smooth((grid_x - mouth) / 0.1) * (1 - 0.9 * works.smooth((grid_y - 2.2) / 0.4))
        lay([[side(x, y) for y in ys] for x in xs], (1.4, middle), np.stack([grid_x, grid_y if sign < 0 else total - grid_y], -1), fade)

    # Round the roof's end, seen from the steps: from its edge out behind the open stretch's walls, and up to the ground.
    edge = [section(mouth, d) for d in ds]
    out = np.linspace(0, 1, 40)[:, None]
    face = []
    for _, y, z in edge:
        side_way = max(0.0, min(1.0, (2.15 - y) / 0.2))  # beside the walls outwards, over the roof upwards
        face.append(((y, z), (y * side_way + ground * (1 - side_way), (middle + math.copysign(half + 0.4, z - middle)) * side_way + z * (1 - side_way))))
    face = np.array(face)
    flat = face[:, 0][None] * (1 - out[..., None]) + face[:, 1][None] * out[..., None]
    points = np.stack([np.full(flat.shape[:2], mouth + 0.006), flat[..., 0], flat[..., 1]], -1)
    works.walls.sheet(points - np.array([works.at[0], 0.0, works.at[1]]), np.array([1.0, 0.0, 0.0]) * np.ones(points.shape),
                      np.stack([flat[..., 1], flat[..., 0]], -1), works.smooth(out / 0.15) * 0.6 * np.ones(flat.shape[:2]))

    works.floor((x0, z0 - 0.2, mouth, z1 + 0.2), [("x", x0), ("x", mouth)])
    steps = 25  # worn stone over the level's own boxes
    tread, rise = (x1 - mouth) / steps, ground / steps
    for n in range(steps):
        kit.block((mouth + (n + 0.5) * tread - works.at[0] + 0.02, rise * (n + 1) - 0.1, middle - works.at[1]), (tread + 0.04, 0.2, 2 * half + 0.4),
                  "flags", bevel=0.018, lods=(0, 1), name="step")
    long = math.hypot(x1 - mouth, ground)
    kit.block(((mouth + x1) / 2 - works.at[0] + 0.05, ground / 2 - 0.09, middle - works.at[1]), (long, 0.1, 2 * half + 0.4), "flags",
              rotate=(0, 0, math.degrees(math.atan2(ground, x1 - mouth))), lods=(2,), name="steps")
    shares = (1.0, 0.4, 0.1)
    works.walls.cut([int(9500 * s) for s in shares], "rock")
    works.floors.cut([int(1500 * s) for s in shares], "floor")
    kit.collide((0, 0, 0), (6, 0.01, 1))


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
    shaft.cut([2300, 800, 200], "shaft")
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
