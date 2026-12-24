"""The catacombs' shell under the first mission: walls, vaults, floors and arches as one continuous piece of masonry per
place, built from the plan (`PLAN`), so that courses run on round corners and vaults really meet: the crypt's nine groin
vaults on four columns, narrow barrel vaults with groined crossings along the passages, arched niches, the ossuary's one
great groin vault, and the collapsed tunnel's rough rock.

Drawn only: what bodies, lamps' shadow rays and guards' eyes meet are the plain boxes of the level (`floor_plan` in
Tools/BuildDemoProject.py), whose inner faces lie where these walls are (`WALL` / 2 inside the plan's lines). The plan's
coordinates are the blockout's (metres, the floor at 0); a piece's pivot is `origin(variant)` there."""

import math

from propgen import shape
from propgen.mesh import normalize

FAMILY = "catacomb"
BUDGET = "big"
KIT = ("shape.py",)
WALL = 0.3
INNER = WALL / 2

# A passage's vault: where it springs from the walls and how far it rises. A half ellipse.
SPRING, RISE = 1.95, 0.9
ENTRY = (1.5, 0.8)
CRYPT = (2.4, 0.55)
OSSUARY = (2.0, 0.95)
NICHE = (1.5, 0.33)
CRYPT_BAY = 7.7 / 3

PLAN = {
    "entry": {"rect": (-18, -6, -12, -3.5)},
    "crypt": {"rect": (-12, -8, -4, 0)},
    "east": {"rect": (-4, -5, 10, -3)},
    "north": {"rect": (-9, -24, -7, -8), "niches": (-21, -17, -13), "side": -1},
    "ossuary": {"rect": (-12, -32, -2, -24)},
    "link": {"rect": (-2, -29, 6, -27)},
    "far": {"rect": (6, -29, 8, -5), "niches": (-24, -18, -12), "side": 1},
    "tunnel": {"rect": (10, -5, 22, -3)},
}
VARIANTS = {name: {"place": name} for name in PLAN}
TUNNEL_MOUTH = 16.0  # from here on the tunnel is open to the sky: its steps climb out through the ground
GROUND = 4.0         # the ground's height over the catacombs' floor


def origin(variant):
    """Where a piece's pivot lies on the plan (x, z): the middle of its rectangle with its niches."""
    x0, z0, x1, z1 = PLAN[variant]["rect"]
    return (x0 + x1 + PLAN[variant].get("side", 0)) / 2, (z0 + z1) / 2


def columns():
    """The crypt's columns (x, z)."""
    x0, z0 = -12 + INNER, -8 + INNER
    return [(x0 + i * CRYPT_BAY, z0 + k * CRYPT_BAY) for i in (1, 2) for k in (1, 2)]


def arc(u, spring, rise):
    """The height of a vault `u` (-1..1) across its span."""
    return spring + rise * math.sqrt(max(0.0, 1 - u * u))


def spread(a, b, n):
    """n + 1 points from a to b, crowded towards the ends (a vault's haunches are steep)."""
    return [(a + b) / 2 - (b - a) / 2 * math.cos(math.pi * k / n) for k in range(n + 1)]


class Shell:
    """Builds in the plan's coordinates; moves everything to the piece's pivot."""

    def __init__(self, prop, at):
        self.prop, self.at = prop, at

    def face(self, part, points, normal, uv, normals=None):
        metres = self.prop.materials[part.material].get("metres_per_repeat", 1.0)
        shape.face(part, [(x - self.at[0], y, z - self.at[1]) for x, y, z in points], normal,
                   [(u / metres, v / metres) for u, v in uv], normals)

    def floor(self, rect, material, lods):
        x0, z0, x1, z1 = rect
        points = [(x0, 0, z0), (x1, 0, z0), (x1, 0, z1), (x0, 0, z1)]
        self.face(shape.part(self.prop, material, lods, "floor"), points, (0, 1, 0), [(x, z) for x, _, z in points])

    def wall(self, axis, line, stations, facing, low, high, material, lods, name="wall"):
        """An upright face on the line x = `line` (axis "x") or z = `line`, through `stations` along it, from low(s) to
        high(s), facing `facing` (+1 / -1) along its axis."""
        part = shape.part(self.prop, material, lods, name)
        normal = (facing, 0, 0) if axis == "x" else (0, 0, facing)
        for a, b in zip(stations, stations[1:]):
            # Just inside the strip, so a step in the outline (an opening's jamb) falls on one side.
            e = (b - a) * 1e-4
            corners = [(a, low(a + e)), (b, low(b - e)), (b, high(b - e)), (a, high(a + e))]
            if corners[2][1] - corners[1][1] < 1e-4 and corners[3][1] - corners[0][1] < 1e-4:
                continue
            self.face(part, [(line, y, s) if axis == "x" else (s, y, line) for s, y in corners], normal,
                      [(s, -y) if material == "ossuary" else (s, y) for s, y in corners])  # skulls have an up: V runs down

    def barrel(self, axis, low, high, a, b, spring, rise, segments, material, lods):
        """A vault over [low, high] running along `axis` from a to b; V goes on from the wall's height round the curve."""
        part = shape.part(self.prop, material, lods, "vault")
        across = spread(low, high, segments)
        middle, half = (low + high) / 2, (high - low) / 2
        ring, v = [], spring
        for n, c in enumerate(across):
            u = (c - middle) / half
            y = arc(u, spring, rise)
            if n:
                v += math.dist((c, y), ring[-1][:2])
            up = normalize((-u / half, -math.sqrt(max(0.0, 1 - u * u)) / rise, 0))
            ring.append((c, y, v, up))
        for (c0, y0, v0, n0), (c1, y1, v1, n1) in zip(ring, ring[1:]):
            four = [(c0, y0, a, v0, n0), (c1, y1, a, v1, n1), (c1, y1, b, v1, n1), (c0, y0, b, v0, n0)]
            along = axis == "z"
            points = [(c, y, s) if along else (s, y, c) for c, y, s, _, _ in four]
            normals = [(n[0], n[1], 0) if along else (0, n[1], n[0]) for *_, n in four]
            self.face(part, points, normals[0] if n0[1] < n1[1] else normals[1], [(s, v) for _, _, s, v, _ in four], normals)

    def groin(self, rect, spring, rise, segments, material, lods):
        """Two vaults crossing over a rectangle: the ceiling is the higher of the two, its groins on the diagonals."""
        x0, z0, x1, z1 = rect
        part = shape.part(self.prop, material, lods, "groin")
        us = spread(-1.0, 1.0, segments)
        mx, mz, hx, hz = (x0 + x1) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (z1 - z0) / 2
        for i in range(segments):
            for k in range(segments):
                corners = [(us[i], us[k]), (us[i + 1], us[k]), (us[i + 1], us[k + 1]), (us[i], us[k + 1])]
                # Cells on a diagonal are split along it.
                split = ((0, 1, 2), (0, 2, 3)) if i == k else ((0, 1, 3), (1, 2, 3))
                for triangle in split:
                    three = [corners[n] for n in triangle]
                    cu, cv = sum(c[0] for c in three) / 3, sum(c[1] for c in three) / 3
                    over_x = abs(cu) < abs(cv)  # the vault curved across x is the higher one here
                    points, normals, uvs = [], [], []
                    for u, w in three:
                        t = u if over_x else w
                        y = arc(t, spring, rise)
                        bend = normalize((-t / (hx if over_x else hz), -max(0.02, math.sqrt(max(0.0, 1 - t * t))) / rise, 0))
                        points.append((mx + hx * u, y, mz + hz * w))
                        normals.append((bend[0], bend[1], 0) if over_x else (0, bend[1], bend[0]))
                        length = spring + math.asin(max(-1, min(1, t))) * (hx if over_x else hz)
                        uvs.append((mz + hz * w, length) if over_x else (mx + hx * u, length))
                    self.face(part, points, (0, -1, 0), uvs, normals)

    def rib(self, axis, at, low, high, spring, rise, lods, width=0.3, depth=0.09, stones=9, posts=True, base=0.0):
        """A dressed arch under a vault at `at` along `axis`, on two shallow pilasters."""
        part = shape.part(self.prop, "dressed_grey", lods, "rib")
        middle, half = (low + high) / 2, (high - low) / 2

        def put(c, y, s):
            return (c, y, s) if axis == "z" else (s, y, c)

        def turn(n):
            return n if axis == "z" else (n[2], n[1], n[0])

        ring = []
        for k in range(stones + 1):
            a = math.pi * (1 - k / stones)
            outer = (middle + half * math.cos(a), spring + rise * math.sin(a))
            inner = (middle + (half - depth) * math.cos(a), spring + (rise - depth) * math.sin(a))
            ring.append((outer, inner))
        s0, s1 = at - width / 2, at + width / 2
        gap = 0.0025 if 0 in lods else 0.0  # the joints between the stones
        for k in range(stones):
            (o0, i0), (o1, i1) = ring[k], ring[k + 1]
            offset = k * 0.61
            length = math.dist(i0, i1)
            self.face(part, [put(*i0, s0), put(*i1, s0), put(*i1, s1), put(*i0, s1)],
                      turn((middle - (i0[0] + i1[0]) / 2, spring - (i0[1] + i1[1]) / 2 - 0.1, 0)),
                      [(offset + gap, 0.05), (offset + length - gap, 0.05), (offset + length - gap, 0.05 + width), (offset + gap, 0.05 + width)])
            for s, sign in ((s0, -1), (s1, 1)):
                self.face(part, [put(*o0, s), put(*o1, s), put(*i1, s), put(*i0, s)], turn((0, 0, sign)),
                          [(offset, 0.2), (offset + length, 0.2), (offset + length, 0.2 - depth), (offset, 0.2 - depth)])
        if posts:
            for side, c in ((1, low), (-1, high)):
                inner = c + side * depth
                for y0, y1, out in ((base, base + 0.22, 0.03), (base + 0.22, spring - 0.12, 0.0), (spring - 0.12, spring, 0.025)):
                    edge, a, b = inner + side * out, s0 - out, s1 + out
                    self.face(part, [put(edge, y0, a), put(edge, y0, b), put(edge, y1, b), put(edge, y1, a)], turn((side, 0, 0)),
                              [(a, y0), (b, y0), (b, y1), (a, y1)])
                    for s, sign in ((a, -1), (b, 1)):
                        self.face(part, [put(c, y0, s), put(edge, y0, s), put(edge, y1, s), put(c, y1, s)], turn((0, 0, sign)),
                                  [(c, y0), (edge, y0), (edge, y1), (c, y1)])
                    if out and 0 in lods:
                        y, sign = (y1, 1) if y0 == base else (y0, -1)
                        self.face(part, [put(c, y, a), put(edge, y, a), put(edge, y, b), put(c, y, b)], (0, sign, 0),
                                  [(c, a), (edge, a), (edge, b), (c, b)])

    def niche(self, line, side, z, material, segments, lods):
        """A burial niche in a passage's wall: from the wall's face (x = `line`) out to the plan's metre, arched."""
        z0, z1 = z + INNER, z + 1 - INNER
        back = line + side * (1.0)
        a, b = min(line, back), max(line, back)
        self.floor((a, z0, b, z1), "flags", lods)
        self.barrel("x", z0, z1, a, b, *NICHE, segments, material, lods)
        for at, facing in ((z0, 1), (z1, -1)):
            self.wall("z", at, [a, b], facing, lambda s: 0.0, lambda s: NICHE[0], material, lods, "niche_side")
        middle, half = (z0 + z1) / 2, (z1 - z0) / 2
        self.wall("x", back, spread(z0, z1, segments), -side, lambda s: 0.0, lambda s: arc((s - middle) / half, *NICHE), material, lods, "niche_back")


def flat(height):
    return lambda s: height


def opening(middle, half, spring, rise):
    """The top of an arched way through a wall: its arch's height inside it, the floor beside it."""
    return lambda s: arc((s - middle) / half, spring, rise) if abs(s - middle) < half else 0.0


def passage(shell, plan, lod, axis, material, joints=(), ribs=(), ends=()):
    """A barrel-vaulted passage along `axis`, its walls broken by niches, with groined joints ((from, to), sides closed)."""
    x0, z0, x1, z1 = plan["rect"]
    segments = (14, 8, 4)[lod]
    lods = (lod,)
    low, high = ((x0, x1) if axis == "z" else (z0, z1))
    low, high = low + INNER, high - INNER
    half = (high - low) / 2
    a, b = ends
    cuts = [a]
    for (j0, j1), closed in joints:
        cuts += [j0, j1]
    cuts.append(b)
    for n in range(0, len(cuts), 2):  # the straight runs between the joints
        s0, s1 = cuts[n], cuts[n + 1]
        if s1 - s0 < 1e-6:
            continue
        shell.barrel(axis, low, high, s0, s1, SPRING, RISE, segments, material, lods)
        for line, side in ((low, -1), (high, 1)):
            holes = [z for z in plan.get("niches", ()) if side == plan.get("side") and s0 <= z <= s1]
            stations = {s0, s1}
            tops = []
            for z in holes:
                stations |= set(spread(z + INNER, z + 1 - INNER, segments))
                tops.append(opening(z + 0.5, 0.5 - INNER, *NICHE))
                shell.niche(line, side, z, material, segments, lods)
            low_of = (lambda s, tops=tops: max((t(s) for t in tops), default=0.0))
            shell.wall("x" if axis == "z" else "z", line, sorted(stations), -side, low_of, flat(SPRING), material, lods)
    for (j0, j1), closed in joints:
        rect = (low, j0, high, j1) if axis == "z" else (j0, low, j1, high)
        shell.groin(rect, SPRING, RISE, segments, material, lods)
        for side_axis, line, facing in closed:
            stations = spread(low, high, segments) if side_axis != ("x" if axis == "z" else "z") else spread(j0, j1, segments)
            middle = (stations[0] + stations[-1]) / 2
            span = (stations[-1] - stations[0]) / 2
            shell.wall(side_axis, line, stations, facing, flat(0.0), lambda s: arc((s - middle) / span, SPRING, RISE), material, lods)
    floor = (low, a, high, b) if axis == "z" else (a, low, b, high)
    shell.floor(floor, "flags", lods)
    if lod < 2:
        for at in ribs:
            shell.rib(axis, at, low, high, SPRING, RISE, lods, stones=(9, 5)[lod])
    return half


def crypt(shell, lod):
    lods, segments = (lod,), (12, 6, 2)[lod]
    x0, z0, x1, z1 = -12 + INNER, -8 + INNER, -4 - INNER, -INNER
    bays_x, bays_z = [x0 + k * CRYPT_BAY for k in range(4)], [z0 + k * CRYPT_BAY for k in range(4)]
    for i in range(3):
        for k in range(3):
            shell.groin((bays_x[i], bays_z[k], bays_x[i + 1], bays_z[k + 1]), *CRYPT, segments, "crypt_stone", lods)
    shell.floor((x0, z0, x1, z1), "flags", lods)

    def ceiling(bays):
        def height(s):
            for a, b in zip(bays, bays[1:]):
                if a - 1e-6 <= s <= b + 1e-6:
                    return arc((s - (a + b) / 2) / ((b - a) / 2), *CRYPT)
            return CRYPT[0]
        return height

    ways = {("x", x0): opening(-4.75, 1.25 - INNER, *ENTRY), ("x", x1): opening(-4.0, 1 - INNER, SPRING, RISE),
            ("z", z0): opening(-8.0, 1 - INNER, SPRING, RISE), ("z", z1): flat(0.0)}
    spans = {("x", x0): (-4.75, 1.25 - INNER), ("x", x1): (-4.0, 1 - INNER), ("z", z0): (-8.0, 1 - INNER)}
    for (axis, line), way in ways.items():
        bays = bays_z if axis == "x" else bays_x
        stations = {s for a, b in zip(bays, bays[1:]) for s in spread(a, b, segments)}
        if (axis, line) in spans:
            middle, half = spans[(axis, line)]
            stations |= set(spread(middle - half, middle + half, segments))
        shell.wall(axis, line, sorted(stations), 1 if line in (x0, z0) else -1, way, ceiling(bays), "crypt_stone", lods)
    if lod < 2:  # arches between the columns, and from them to half columns on the walls
        for axis, lines, bays in (("x", bays_x[1:3], bays_z), ("z", bays_z[1:3], bays_x)):
            for at in lines:
                for a, b in zip(bays, bays[1:]):
                    shell.rib(axis, at, a, b, *CRYPT, lods, width=0.26, depth=0.1, stones=(9, 5)[lod], posts=False)


def ossuary(shell, lod):
    lods, segments = (lod,), (24, 12, 6)[lod]
    x0, z0, x1, z1 = -12 + INNER, -32 + INNER, -2 - INNER, -24 - INNER
    shell.groin((x0, z0, x1, z1), *OSSUARY, segments, "crypt_stone", lods)
    shell.floor((x0, z0, x1, z1), "flags", lods)
    for axis, line, facing, a, b, way in (("x", x0, 1, z0, z1, None), ("x", x1, -1, z0, z1, (-28.0, 1 - INNER)),
                                          ("z", z0, 1, x0, x1, None), ("z", z1, -1, x0, x1, (-8.0, 1 - INNER))):
        stations = set(spread(a, b, segments))
        low = flat(0.0)
        if way:
            stations |= set(spread(way[0] - way[1], way[0] + way[1], (14, 8, 4)[lod]))
            low = opening(*way, SPRING, RISE)
        shell.wall(axis, line, sorted(stations), facing, low,
                   lambda s, a=a, b=b: arc((s - (a + b) / 2) / ((b - a) / 2), *OSSUARY), "ossuary", lods)


def tunnel(shell, lod):
    """Rough rock round the tunnel's boxes, never more than a few centimetres inside them; its east half climbs into the
    open."""
    x0, x1 = 10.0, 22.0
    z0, z1 = -5 + INNER, -3 - INNER
    lods = (lod,)
    part = shape.part(shell.prop, "rock", lods, "rock")
    step, around = (0.4, 1.0, 3.0)[lod], (18, 10, 6)[lod]
    middle, half = (z0 + z1) / 2, (z1 - z0) / 2

    def put(x, t):
        """The rock at `t` (0..1) round the section, from the floor on one side over the roof to the other."""
        wall, roof = 2.0, 2 * half
        total = 2 * wall + roof
        d = t * total
        if d < wall:
            z, y, out = z0, d, (0, -1)
        elif d < wall + roof:
            u = (d - wall) / roof * 2 - 1
            z, y, out = middle + half * u, 2.0 + 0.75 * math.sqrt(max(0.0, 1 - u * u)), (0.75, 0.3 * u)
        else:
            z, y, out = z1, total - d, (0, 1)
        rough = 0.5 + 0.5 * shape.noise((x * 1.1, y * 1.3, z * 1.3 + 7), 3) + 0.35 * shape.noise((x * 3.1, y * 3.3, z * 3), 5)
        push = max(-0.03, 0.17 * rough) * min(1.0, (x - x0) / 0.8 + 0.05)  # flush with the passage where it starts
        return (x, max(0.0, y + out[0] * push), z + out[1] * push)

    def side(x, t, z_line, sign):
        """The open stretch's walls, from the floor to the ground above."""
        y = GROUND * t
        rough = 0.5 + 0.5 * shape.noise((x * 1.1, y * 1.3, z_line * 1.3 + 7), 3) + 0.35 * shape.noise((x * 3.1, y * 3.3, z_line * 3), 5)
        push = -0.012 - 0.03 * max(0.0, rough) if y > 2.5 else max(-0.03, 0.17 * rough)  # in front of the ground's cut edge
        return (x, y, z_line + sign * push)

    def sheet(rows, towards, uv=lambda p: (p[0], p[1] + (p[2] if p[1] > 2.0 else 0))):
        """Triangles over a grid of points, shaded round, facing `towards`(middle)."""
        normals = {}
        faces = []
        for i in range(len(rows) - 1):
            for k in range(len(rows[i]) - 1):
                for keys in (((i, k), (i, k + 1), (i + 1, k + 1)), ((i, k), (i + 1, k + 1), (i + 1, k))):
                    p = [rows[a][b] for a, b in keys]
                    n = tuple(shape.cross(shape.sub(p[1], p[0]), shape.sub(p[2], p[0])))
                    centre = tuple(sum(c[j] for c in p) / 3 for j in range(3))
                    if shape.dot(n, shape.sub(towards(centre), centre)) < 0:
                        n = tuple(-c for c in n)
                    faces.append((keys, n))
                    for key in keys:
                        old = normals.get(key, (0, 0, 0))
                        normals[key] = tuple(o + c for o, c in zip(old, n))
        for keys, n in faces:
            points = [rows[a][b] for a, b in keys]
            smooth = [normalize(normals[key]) for key in keys]
            smooth = [s if shape.dot(s, n) > 0 else normalize(n) for s in smooth]
            shell.face(part, points, n, [uv(p) for p in points], smooth)

    count = max(1, round((TUNNEL_MOUTH - x0) / step))
    xs = [x0 + (TUNNEL_MOUTH - x0) * k / count for k in range(count + 1)]
    axis_of = (lambda c: (c[0], 1.4, middle))
    sheet([[put(x, k / around) for k in range(around + 1)] for x in xs], axis_of)
    count = max(1, round((x1 - TUNNEL_MOUTH) / step))
    xs = [TUNNEL_MOUTH + (x1 - TUNNEL_MOUTH) * k / count for k in range(count + 1)]
    tall = (10, 5, 2)[lod]
    for z_line, sign in ((z0, -1), (z1, 1)):
        sheet([[side(x, k / tall, z_line, sign) for k in range(tall + 1)] for x in xs], axis_of)
    # Round the roof's end: from its rough edge out behind the open stretch's walls, and up to the ground.
    ring = [put(TUNNEL_MOUTH, k / around) for k in range(around + 1)]
    for sign, points in ((-1, [p for p in ring if p[2] < middle and p[1] <= 2.01]), (1, [p for p in ring if p[2] > middle and p[1] <= 2.01])):
        if len(points) > 1:
            sheet([[(TUNNEL_MOUTH + 0.004, y, z) for _, y, z in points], [(TUNNEL_MOUTH + 0.004, y, middle + sign * (half + 0.4)) for _, y, _ in points]],
                  lambda c: (c[0] + 1, c[1], c[2]), uv=lambda p: (p[2], p[1]))
    lip = [put(TUNNEL_MOUTH, k / around) for k in range(around + 1)]
    lip = [(y, z) for _, y, z in lip if y >= 1.85]
    if len(lip) > 1:
        lip = [(1.5, z0 - 0.3), (lip[0][0], z0 - 0.3)] + lip + [(lip[-1][0], z1 + 0.3), (1.5, z1 + 0.3)]
        sheet([[(TUNNEL_MOUTH + 0.012, y, z) for y, z in lip], [(TUNNEL_MOUTH + 0.012, GROUND, z) for _, z in lip]],
              lambda c: (c[0] + 1, c[1], c[2]), uv=lambda p: (p[2], p[1]))
    shell.floor((x0, z0 - 0.2, TUNNEL_MOUTH, z1 + 0.2), "earth", lods)
    # The steps out: worn stone (the level's own boxes under them, STEP_RISE high).
    steps = 25
    tread = (x1 - TUNNEL_MOUTH) / steps
    stone = shape.part(shell.prop, "flags", lods, "steps")
    if lod == 2:
        shell.face(stone, [(TUNNEL_MOUTH, 0, z0), (x1, GROUND, z0), (x1, GROUND, z1), (TUNNEL_MOUTH, 0, z1)], (-1, 1, 0),
                   [(0, z0), (7, z0), (7, z1), (0, z1)])
        return
    for n in range(steps):
        x, y = TUNNEL_MOUTH + n * tread, GROUND * n / steps
        top = GROUND * (n + 1) / steps
        shell.face(stone, [(x, y, z0 - 0.2), (x, top, z0 - 0.2), (x, top, z1 + 0.2), (x, y, z1 + 0.2)], (-1, 0, 0),
                   [(y + n * 0.3, z0), (top + n * 0.3, z0), (top + n * 0.3, z1), (y + n * 0.3, z1)])
        shell.face(stone, [(x, top, z0 - 0.2), (x + tread, top, z0 - 0.2), (x + tread, top, z1 + 0.2), (x, top, z1 + 0.2)], (0, 1, 0),
                   [(x + n * 0.3, z0), (x + n * 0.3 + tread, z0), (x + n * 0.3 + tread, z1), (x + n * 0.3, z1)])


def build(prop, place):
    shell = Shell(prop, origin(place))
    plan = PLAN[place]
    for lod in range(3):
        lods = (lod,)
        if place == "entry":
            x0, z0, z1 = -18 + INNER, -6 + INNER, -3.5 - INNER
            segments = (16, 8, 4)[lod]
            shell.barrel("x", z0, z1, x0, -12 + INNER, *ENTRY, segments, "crypt_stone", lods)
            for line, facing in ((z0, 1), (z1, -1)):
                shell.wall("z", line, [x0, -12 + INNER], facing, flat(0.0), flat(ENTRY[0]), "crypt_stone", lods)
            shell.wall("x", x0, spread(z0, z1, segments), 1, flat(0.0), lambda s: arc((s + 4.75) / 1.1, *ENTRY), "crypt_stone", lods)
            shell.floor((x0, z0, -12 + INNER, z1), "flags", lods)
            if lod < 2:
                for x in (-16.2, -14.1, -12.0):
                    shell.rib("x", x, z0, z1, *ENTRY, lods, stones=(9, 5)[lod])
        elif place == "crypt":
            crypt(shell, lod)
        elif place == "ossuary":
            ossuary(shell, lod)
        elif place == "tunnel":
            tunnel(shell, lod)
        elif place == "east":
            passage(shell, plan, lod, "x", "crypt_stone_dark", joints=[((6 + INNER, 8 - INNER), [("z", -3 - INNER, -1)])],
                    ribs=(-3.95, -0.6, 2.75, 5.95, 8.05, 9.9), ends=(-4 - INNER, 10.0))
        elif place == "north":
            passage(shell, plan, lod, "z", "crypt_stone_dark", ribs=(-23.95, -18.5, -14.5, -10.6, -8.05), ends=(-24 - INNER, -8 + INNER))
        elif place == "link":
            passage(shell, plan, lod, "x", "stone_mossy", ribs=(-1.95, 0.7, 3.35, 5.95), ends=(-2 - INNER, 6 + INNER))
        else:
            passage(shell, plan, lod, "z", "stone_mossy",
                    joints=[((-29 + INNER, -27 - INNER), [("z", -29 + INNER, 1), ("x", 8 - INNER, -1)])],
                    ribs=(-26.95, -21.0, -15.0, -9.6, -5.05), ends=(-29 + INNER, -5 + INNER))
    x0, z0, x1, z1 = plan["rect"]
    prop.collide((0, 0.0, 0), ((x1 - x0) / 2, 0.01, (z1 - z0) / 2))  # none of its own in the level (see above)
