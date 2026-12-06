"""The Blender half of PropGen: runs inside Blender (`blender --background`), builds a family's variants with
Blender's mesh tools (bmesh: bevelled stone blocks) and hands the faces back as JSON (Tools/PropGen/README.md,
"Blender"). PropGen's own writer, provenance and checks take it from there, so a Blender family's files are made
like every other family's.

    Blender --background --factory-startup --python-exit-code 1 --python blender_kit.py -- <family.py> <request.json> <result.json>

The request holds the materials (config.json) and the variants to build; the result holds, per variant, its parts
(material, levels of detail, name, faces with points, normals and UVs) and collision boxes. Coordinates are the
engine's: metres, Y up, the pivot at the middle of the base.

UVs are in metres of the material's texture (`metres_per_repeat`), from the prop's own coordinates, so blocks of one
wall continue each other's stones: "box" projects each face along its main axis; ("arc", cx, cy, radius) unrolls a
surface curved around a line along Z (a vault: U around the curve, V along Z); ("lathe", radius) one turned around
the vertical axis (a column's shaft); ("tube", radius) a rod swept along a path, for untextured materials.
Soft things (cushions, mattresses, cloth laid over a top or hung from a rod) are modelled in their resting shape: no
cloth simulation.
"""

import importlib.util
import json
import math
import sys
from pathlib import Path

try:
    import bmesh  # Blender's own module
except ImportError:  # outside Blender only the UV helpers are used (the tests)
    bmesh = None

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from propgen.mesh import apply, rotation  # noqa: E402

DIGITS = 6


class Kit:
    """What a Blender family's build(kit, **parameters) builds with."""

    def __init__(self, materials):
        self.materials = materials
        self.parts = []
        self.collision = []

    # ---------------------------------------------------------------- building blocks

    def block(self, centre, size, material, rotate=(0, 0, 0), bevel=0.0, lods=(0, 1, 2), name="block", uv="box"):
        """A box `size` (x, y, z) around `centre`, turned by `rotate` (Euler degrees, as the engine's Transform);
        `bevel` metres off every edge in LOD0 (the other levels get the plain box)."""
        hx, hy = size[0] / 2, size[1] / 2
        self.prism([(-hx, -hy), (hx, -hy), (hx, hy), (-hx, hy)], size[2], material, rotate=rotate, at=centre,
                   bevel=bevel, lods=lods, name=name, uv=uv)

    def prism(self, polygon, depth, material, rotate=(0, 0, 0), at=(0, 0, 0), bevel=0.0, lods=(0, 1, 2), name="prism",
              uv="box"):
        """A convex polygon [(x, y), ...] (counter-clockwise seen from +Z) extruded along Z over `depth` around z = 0,
        then turned by `rotate` and moved to `at`: a voussoir, a keystone, a quoin. `bevel` as in block()."""
        m = rotation(rotate)
        bevelled = bevel > 0 and 0 in lods
        if bevelled:
            self._add(self._prism_mesh(polygon, depth, bevel), m, at, material, (0,), name, uv)
        rest = tuple(lod for lod in lods if not (bevelled and lod == 0))
        if rest:
            self._add(self._prism_mesh(polygon, depth, 0.0), m, at, material, rest, name, uv)

    def surface(self, rows, material, lods=(0, 1, 2), name="surface", uv="box", smooth=True):
        """A curved sheet through a grid of points (rows of columns), its faces counter-clockwise seen from the side
        they face: rows[i][j], rows[i][j + 1], rows[i + 1][j + 1], rows[i + 1][j]. `smooth` shades it round with
        Blender's vertex normals (a vault's intrados, a column's shaft)."""
        bm = bmesh.new()
        grid = []
        for row in rows:
            verts = [bm.verts.new(p) for p in row[:-1]]
            # A closed ring (a lathe's last point on its first) shares the seam's vertex, so it shades across it.
            closed = math.dist(row[0], row[-1]) < 1e-9
            grid.append(verts + [verts[0] if closed else bm.verts.new(row[-1])])
        for i in range(len(grid) - 1):
            for j in range(len(grid[i]) - 1):
                bm.faces.new((grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]))
        bm.normal_update()
        self._add(bm, rotation((0, 0, 0)), (0, 0, 0), material, lods, name, uv, smooth)

    def lathe(self, profile, segments, material, lods=(0, 1, 2), name="lathe", smooth=True, inside=False):
        """A surface turned around the vertical axis: `profile` [(radius, height), ...] from the bottom up, in
        `segments` sides, shaded round (a column's shaft, its base and capital). Open at both ends. `inside` turns its
        faces towards the axis (the inner wall of a basket)."""
        angles = [2 * math.pi * (segments - s) / segments for s in range(segments + 1)]
        if inside:
            angles.reverse()
        rows = [[(r * math.cos(a), h, r * math.sin(a)) for a in angles] for r, h in profile]
        radius = sum(r for r, _ in profile) / len(profile)
        self.surface(rows, material, lods, name, uv=("lathe", radius), smooth=smooth)

    def disc(self, radius, height, segments, material, up=True, lods=(0, 1, 2), name="disc"):
        """A flat round face at `height`, facing up (a basket's floor seen from inside) or down (its foot)."""
        angles = [2 * math.pi * s / segments for s in range(segments)]
        ring = [(radius * math.cos(a), height, radius * math.sin(a)) for a in angles]
        bm = bmesh.new()
        verts = [bm.verts.new(p) for p in (ring if not up else list(reversed(ring)))]
        bm.faces.new(verts)
        bm.normal_update()
        self._add(bm, rotation((0, 0, 0)), (0, 0, 0), material, lods, name, "box")

    def tube(self, path, radius, sides, material, lods=(0, 1, 2), name="tube", closed=False):
        """A round rod swept along `path` [(x, y, z), ...] (a basket's handle and rim, a bent willow), shaded round.
        `closed` joins the path's end to its start (a ring)."""
        points = list(path) + ([path[0]] if closed else [])
        count = len(points)
        rows = []
        normal = None
        for i, p in enumerate(points):
            before = points[i - 1] if i > 0 else (points[-2] if closed else p)
            after = points[i + 1] if i + 1 < count else (points[1] if closed else p)
            t = _normalize(tuple(a - b for a, b in zip(after, before)))
            if normal is None:
                reference = (0.0, 1.0, 0.0) if abs(t[1]) < 0.9 else (1.0, 0.0, 0.0)
                normal = _normalize(_cross(t, reference))
            else:
                # Carry the frame along the path (no twist): the last normal made square to the new tangent.
                dot = sum(a * b for a, b in zip(normal, t))
                normal = _normalize(tuple(n - dot * c for n, c in zip(normal, t)))
            b = _cross(t, normal)
            ring = []
            for k in range(sides + 1):
                a = 2 * math.pi * (k % sides) / sides
                ring.append(tuple(p[j] + radius * (math.cos(a) * normal[j] + math.sin(a) * b[j]) for j in range(3)))
            rows.append(ring)
        self.surface(rows, material, lods, name, uv=("tube", radius), smooth=True)

    def polygon(self, points, material, lods=(0, 1, 2), name="cap"):
        """A flat face through `points` [(x, y, z), ...], counter-clockwise seen from the side it faces (a sack's
        bottom and its tied top)."""
        bm = bmesh.new()
        bm.faces.new([bm.verts.new(p) for p in points])
        bm.normal_update()
        self._add(bm, rotation((0, 0, 0)), (0, 0, 0), material, lods, name, "box")

    def sheet(self, rows, material, lods=(0, 1, 2), name="sheet", both=True):
        """Cloth: surface() shaded round and, with `both`, its back as well (the same points facing the other way), so
        a curtain or a tablecloth's hang has an inside."""
        self.surface(rows, material, lods, name)
        if both:
            self.surface([list(reversed(row)) for row in rows], material, lods, name)

    def cushion(self, centre, size, material, power=4.0, grid=(8, 6), sag=0.0, lods=(0, 1, 2), name="cushion"):
        """A soft stuffed shape `size` (x, y, z) around `centre`: a top and a bottom that bulge from a seam round its
        middle, |x|^p + ... rounded by `power` (2: a pillow, 6: a mattress's flat top and steep sides). `grid`
        samples across x and z, bunched at the rim where it rounds; `sag` dents the top's middle (a head's hollow)."""
        hx, hy, hz = size[0] / 2, size[1] / 2, size[2] / 2

        def samples(n):
            return [math.sin(math.pi / 2 * (2 * k / n - 1)) for k in range(n + 1)]

        def bulge(t):
            return max(1.0 - abs(t) ** power, 0.0) ** (1.0 / power)

        xs, zs = samples(grid[0]), samples(grid[1])
        for side in (1, -1):
            rows = []
            for tz in zs:
                row = []
                for tx in (list(reversed(xs)) if side == 1 else xs):
                    lift = hy * bulge(tx) * bulge(tz) - (sag * (1 - tx * tx) * (1 - tz * tz) if side == 1 else 0.0)
                    row.append((centre[0] + hx * tx, centre[1] + side * lift, centre[2] + hz * tz))
                rows.append(row)
            self.surface(rows, material, lods, name)

    def drape(self, top, height, drops, material, radius=0.03, folds=(0.02, 0.3), spacing=0.25, bend=3, hang=3,
              at=(0.0, 0.0), lods=(0, 1, 2), name="cloth", both=True):
        """Cloth laid flat over a top `top` (x, z size, centred on `at`) at `height`, hanging over its edges by `drops`
        (-x, +x, -z, +z: metres below the top; 0 ends the cloth at that edge). It bends over each edge round `radius`
        and falls straight, its corners lower than its sides as a square cloth's are, in folds (amplitude, period) that
        only ever push outwards and deepen towards the hem;
        what would reach below the floor (y = 0) lies on it instead. `spacing`: samples across the top (metres, or
        (along x, along z): fine along a side whose fall has folds); `bend`, `hang`: samples round the edge and down the fall."""
        hx, hz = top[0] / 2, top[1] / 2
        r = min([radius] + [d for d in drops if d > 0])
        quarter = r * math.pi / 2
        longest = max(max(drops) - r, 1e-6)

        def outward(drop):
            if drop <= 0:
                return []
            steps = [quarter * k / bend for k in range(1, bend + 1)]
            fall = drop - r
            return steps + ([quarter + fall * k / hang for k in range(1, hang + 1)] if fall > 1e-6 else [])

        steps = spacing if isinstance(spacing, (tuple, list)) else (spacing, spacing)

        def axis(half, low, high, step):
            count = max(1, math.ceil(2 * half / step))
            inner = [-half + 2 * half * k / count for k in range(count + 1)]
            return [-half - d for d in reversed(outward(low))] + inner + [half + d for d in outward(high)]

        def place(u, v):
            cu, cv = max(-hx, min(hx, u)), max(-hz, min(hz, v))
            length = math.hypot(u - cu, v - cv)
            if length < 1e-9:
                return (at[0] + u, height, at[1] + v)
            du, dv = (u - cu) / length, (v - cv) / length
            d = length
            if d <= quarter:
                out, down = r * math.sin(d / r), r * (1 - math.cos(d / r))
            else:
                fall = d - quarter
                wave = 2 * math.pi * (cu + cv + 0.3 * (du + dv)) / folds[1]
                # A corner falls as a cone, spreading as it hangs, its folds taken up by the spread.
                corner = 2 * abs(du * dv)
                out = r + 0.3 * fall * corner + folds[0] * (1 - corner) * min(fall / longest, 1.0) * (1 + math.sin(wave)) / 2
                down = r + fall
                if down > height:  # on the floor: what is left lies outwards
                    out, down = out + down - height, height
            return (at[0] + cu + du * out, height - down, at[1] + cv + dv * out)

        us, vs = axis(hx, drops[0], drops[1], steps[0]), axis(hz, drops[2], drops[3], steps[1])
        rows = [[place(u, v) for u in reversed(us)] for v in vs]
        self.sheet(rows, material, lods, name, both)

    def collide(self, centre, half_extents):
        """A collision box (the engine's BoxCollider, axis-aligned), in the prop's space."""
        self.collision.append(([round(v, 4) for v in centre], [round(v, 4) for v in half_extents]))

    # ---------------------------------------------------------------- inside

    @staticmethod
    def _prism_mesh(polygon, depth, bevel):
        bm = bmesh.new()
        front = [bm.verts.new((x, y, depth / 2)) for x, y in polygon]
        back = [bm.verts.new((x, y, -depth / 2)) for x, y in polygon]
        bm.faces.new(front)
        bm.faces.new(list(reversed(back)))
        count = len(polygon)
        for i in range(count):
            j = (i + 1) % count
            bm.faces.new((front[i], back[i], back[j], front[j]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        if bevel > 0:
            bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, offset_type="OFFSET", profile_type="SUPERELLIPSE",
                            segments=1, profile=0.5, affect="EDGES", clamp_overlap=True)
        bm.normal_update()
        return bm

    def _add(self, bm, m, at, material, lods, name, uv, smooth=False):
        per_metre = 1.0 / self.materials[material].get("metres_per_repeat", 1.0)
        faces = []
        for face in bm.faces:
            points = [tuple(at[i] + c for i, c in enumerate(apply(m, tuple(loop.vert.co)))) for loop in face.loops]
            normal = apply(m, tuple(face.normal))
            normals = [apply(m, tuple(loop.vert.normal)) for loop in face.loops] if smooth else None
            faces.append({"points": [[round(c, DIGITS) for c in p] for p in points],
                          "normal": [round(c, DIGITS) for c in normal],
                          "uvs": [[round(c, DIGITS) for c in t] for t in uvs_of(points, normal, uv, per_metre)],
                          **({"normals": [[round(c, DIGITS) for c in n] for n in normals]} if normals else {})})
        bm.free()
        self.parts.append({"material": material, "lods": list(lods), "name": name, "faces": faces})


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _normalize(a):
    length = math.sqrt(sum(c * c for c in a)) or 1.0
    return tuple(c / length for c in a)


def uvs_of(points, normal, uv, per_metre):
    if uv == "box":
        axis = max(range(3), key=lambda i: abs(normal[i]))
        u_axis, v_axis = {0: (2, 1), 1: (0, 2), 2: (0, 1)}[axis]
        return [(p[u_axis] * per_metre, p[v_axis] * per_metre) for p in points]
    kind = uv[0]
    if kind == "arc":
        _, cx, cy, radius = uv
        angles = [math.atan2(p[1] - cy, p[0] - cx) for p in points]
        return [(a * radius * per_metre, p[2] * per_metre) for a, p in zip(unwrap(angles), points)]
    if kind == "lathe":
        _, radius = uv
        angles = [math.atan2(p[2], p[0]) for p in points]
        return [(a * radius * per_metre, p[1] * per_metre) for a, p in zip(unwrap(angles), points)]
    if kind == "tube":
        # Untextured rods (wicker, iron): any steady numbers do; along the rod by its length, round by the angle.
        return [((p[0] + p[2]) * per_metre, p[1] * per_metre) for p in points]
    raise ValueError(f"unknown UV mapping {uv!r}")


def unwrap(angles):
    """Angles moved by whole turns to lie within half a turn of the first: a face across the seam stays whole."""
    first = angles[0]
    return [a + 2 * math.pi * round((first - a) / (2 * math.pi)) for a in angles]


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:]
    family_path, request_path, result_path = arguments
    spec = importlib.util.spec_from_file_location("family", family_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    request = json.loads(Path(request_path).read_text(encoding="utf-8"))
    result = {}
    for variant, parameters in request["variants"].items():
        kit = Kit(request["materials"])
        module.build(kit, **parameters)
        result[variant] = {"parts": kit.parts, "collision": kit.collision}
    Path(result_path).write_text(json.dumps(result), encoding="utf-8")


if __name__ == "__main__":
    main()
