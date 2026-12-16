"""The prop kit: props built from boards, beams, staves and iron, as flat-shaded parts (Tools/PropGen/README.md).

Coordinates are the engine's: metres, Y up, the prop's pivot at the middle of its base. A part is a list of planar
faces with outward normals and UVs; parts carry a material name (config.json "materials") and the lowest level of
detail they belong to (`lods`: (0, 1, 2) in every level, (0,) the full model only: single boards, nails, thin bands;
(1,) or (2,) simpler stand-ins: a side as one slab, the whole crate as one box).

UVs are in metres of the material's texture (`metres_per_repeat`). Wood follows its grain: the texture's boards run
along V, and a board-sized part (`board=True`) is mapped onto one of the texture's boards so the gaps between the
texture's boards fall on the part's edges.
"""

import math
import random


# ------------------------------------------------------------------------------------------------ vectors

def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normalize(a):
    length = math.sqrt(dot(a, a))
    return scale(a, 1.0 / length) if length > 0 else a


def rotation(degrees):
    """3x3 rotation (rows) from Euler degrees (x, y, z), applied in the order Z, X, Y (yaw last), like the engine's
    Transform: a part is tilted first, then turned."""
    rx, ry, rz = (math.radians(d) for d in degrees)
    cx, sx, cy, sy, cz, sz = math.cos(rx), math.sin(rx), math.cos(ry), math.sin(ry), math.cos(rz), math.sin(rz)
    x = ((1, 0, 0), (0, cx, -sx), (0, sx, cx))
    y = ((cy, 0, sy), (0, 1, 0), (-sy, 0, cy))
    z = ((cz, -sz, 0), (sz, cz, 0), (0, 0, 1))
    return matmul(y, matmul(x, z))


def matmul(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def apply(m, v):
    return (dot(m[0], v), dot(m[1], v), dot(m[2], v))


IDENTITY = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
AXES = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
AXIS = {"x": 0, "y": 1, "z": 2}


# ------------------------------------------------------------------------------------------------ the prop

class Face:
    """A planar face; `vertex_normals` (one per point) shade it smoothly, else every point takes `normal`."""
    __slots__ = ("points", "normal", "uvs", "vertex_normals")

    def __init__(self, points, normal, uvs, vertex_normals=None):
        self.points, self.normal, self.uvs, self.vertex_normals = points, normal, uvs, vertex_normals


class Part:
    __slots__ = ("material", "lods", "faces", "name")

    def __init__(self, material, lods, name):
        self.material, self.lods, self.name, self.faces = material, tuple(lods), name, []


class Prop:
    """A prop under construction. `materials` is config.json's "materials"; `seed` fixes every random choice (which
    of the texture's boards a board shows, where a texture starts)."""

    def __init__(self, materials, seed):
        self.materials = materials
        self.random = random.Random(seed)
        self.parts = []
        self.collision = []  # boxes: (centre, half extents), in the prop's space

    # ---------------------------------------------------------------- building blocks

    def box(self, centre, size, material, rotate=(0, 0, 0), grain=None, board=False, lods=(0, 1, 2), name="box",
            aligned=False):
        """A box `size` (x, y, z) metres around `centre`, turned by `rotate` (Euler degrees). `grain`: the local axis
        ("x", "y", "z") the wood runs along (default: the longest). `board`: map the part onto one of the texture's
        boards across its width. `aligned`: UVs from the prop's own coordinates rather than the part's, so the pieces
        of one wall around an opening continue each other's texture (unturned parts only)."""
        part = Part(material, lods, name)
        half = [s / 2.0 for s in size]
        grain_axis = AXIS[grain] if grain else max(range(3), key=lambda i: size[i])
        m = rotation(rotate)
        spec = self.materials[material]
        per_metre = 1.0 / spec.get("metres_per_repeat", 1.0)
        boards = spec.get("boards_per_repeat")
        offset = (self.random.random(), self.random.random())
        board_index = self.random.randrange(boards) if boards else 0
        if aligned:
            offset = None
        for i in range(3):
            j, k = (i + 1) % 3, (i + 2) % 3
            # V along the grain when the face shows it, else along the face's longer side.
            if grain_axis in (j, k):
                v_axis = grain_axis
            else:
                v_axis = j if size[j] >= size[k] else k
            u_axis = k if v_axis == j else j
            for sign in (1, -1):
                normal = scale(AXES[i], sign)
                corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
                if sign < 0:
                    corners.reverse()
                points, uvs = [], []
                for a, b in corners:
                    local = [0.0, 0.0, 0.0]
                    local[i] = sign * half[i]
                    local[j] = a * half[j]
                    local[k] = b * half[k]
                    points.append(add(centre, apply(m, tuple(local))))
                    u_local, v_local = local[u_axis], local[v_axis]
                    if board and boards and v_axis == grain_axis:
                        u = ((u_local + half[u_axis]) / (2 * half[u_axis]) + board_index) / boards
                    elif offset is None:
                        u = (u_local + centre[u_axis]) * per_metre
                    else:
                        u = u_local * per_metre + offset[0]
                    v = (v_local + centre[v_axis]) * per_metre if offset is None else v_local * per_metre + offset[1]
                    uvs.append((u, v))
                part.faces.append(Face(points, apply(m, normal), uvs))
        self.parts.append(part)
        return part

    def lathe(self, profile, segments, material, centre=(0, 0, 0), lods=(0, 1, 2), name="lathe", caps=(False, False),
              board=False, phase=0.0, smooth=False, inside=False, rotate=(0, 0, 0)):
        """A solid of revolution around the vertical axis through `centre`, turned about `centre` by `rotate` (Euler
        degrees: (0, 0, 90) lays it on its side along X, a cask on its cradle): `profile` is a list of (radius, height)
        from the bottom up; `segments` flat sides (a barrel's staves when `board`: each side one texture board).
        `caps` closes the bottom / top with a flat disc. `smooth` shades it round (thrown pottery) instead of flat
        (staves). `inside` turns every face inwards: the inner wall of an open vessel, its floor a bottom cap facing up.
        A profile running outwards at one height faces down (a ledge's underside), inwards faces up (a rim's top)."""
        part = Part(material, lods, name)
        spec = self.materials[material]
        per_metre = 1.0 / spec.get("metres_per_repeat", 1.0)
        boards = spec.get("boards_per_repeat")
        offset = (self.random.random(), self.random.random())
        angles = [phase + 2 * math.pi * s / segments for s in range(segments + 1)]

        def at(radius, height, angle):
            return (centre[0] + radius * math.cos(angle), centre[1] + height, centre[2] + radius * math.sin(angle))

        # Smooth shading: per profile point, the mean of its segments' outward normals in the (radius, height) plane.
        flat_normals = []
        for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
            dr, dh = r1 - r0, h1 - h0
            length = math.hypot(dr, dh) or 1.0
            flat_normals.append((dh / length, -dr / length))
        ring_normals = []
        for k in range(len(profile)):
            near = flat_normals[max(k - 1, 0):k + 1]
            nr, nh = sum(n[0] for n in near), sum(n[1] for n in near)
            length = math.hypot(nr, nh) or 1.0
            ring_normals.append((nr / length, nh / length))
        sign = -1.0 if inside else 1.0

        def vertex_normal(k, angle):
            nr, nh = ring_normals[k]
            return (sign * nr * math.cos(angle), sign * nh, sign * nr * math.sin(angle))

        def finish(points, normal, uvs, normals=None):
            if inside:
                points, uvs = points[::-1], uvs[::-1]
                normal = scale(normal, -1.0)
                normals = normals[::-1] if normals else None
            part.faces.append(Face(points, normal, uvs, normals))

        for s in range(segments):
            a0, a1 = angles[s], angles[s + 1]
            board_index = self.random.randrange(boards) if boards else 0
            v_offset = self.random.random()
            for k, ((r0, h0), (r1, h1)) in enumerate(zip(profile, profile[1:])):
                # Counter-clockwise seen from outside: bottom a0, bottom a1, top a1, top a0 (angles grow towards -Z
                # when seen from +X, so the order runs a1 before a0 at the bottom).
                points = [at(r0, h0, a1), at(r0, h0, a0), at(r1, h1, a0), at(r1, h1, a1)]
                normal = normalize(cross(sub(points[1], points[0]), sub(points[3], points[0])))
                width0 = 2 * r0 * math.sin((a1 - a0) / 2)
                width1 = 2 * r1 * math.sin((a1 - a0) / 2)
                if board and boards:
                    us = [(1 + board_index) / boards, board_index / boards, board_index / boards, (1 + board_index) / boards]
                else:
                    u0 = (s * width0) * per_metre + offset[0]
                    us = [u0 + width0 * per_metre, u0, u0, u0 + width1 * per_metre]
                vs = [h0 * per_metre + v_offset, h0 * per_metre + v_offset, h1 * per_metre + v_offset, h1 * per_metre + v_offset]
                normals = ([vertex_normal(k, a1), vertex_normal(k, a0), vertex_normal(k + 1, a0), vertex_normal(k + 1, a1)]
                           if smooth else None)
                finish(points, normal, list(zip(us, vs)), normals)
        for index, closed in enumerate(caps):
            if not closed:
                continue
            radius, height = profile[0] if index == 0 else profile[-1]
            ring = [at(radius, height, a) for a in angles[:-1]]
            normal = (0.0, -1.0, 0.0) if index == 0 else (0.0, 1.0, 0.0)
            if index == 1:
                ring.reverse()
            uvs = [((p[0] - centre[0]) * per_metre + offset[0], (p[2] - centre[2]) * per_metre + offset[1]) for p in ring]
            finish(ring, normal, uvs)
        if any(rotate):
            m = rotation(rotate)
            for face in part.faces:
                face.points = [add(centre, apply(m, sub(p, centre))) for p in face.points]
                face.normal = apply(m, face.normal)
                if face.vertex_normals:
                    face.vertex_normals = [apply(m, n) for n in face.vertex_normals]
        self.parts.append(part)
        return part

    def prism(self, polygon, depth, material, z=0.0, lods=(0, 1, 2), name="prism"):
        """A convex polygon `polygon` [(x, y), ...] (counter-clockwise seen from +Z) extruded along Z over `depth`
        metres around `z`: a gable's triangle. Its front and back take the prop's own coordinates (like `aligned`
        boxes), its sides run along each edge."""
        part = Part(material, lods, name)
        per_metre = 1.0 / self.materials[material].get("metres_per_repeat", 1.0)
        front, back = z + depth / 2, z - depth / 2
        ring = [(x, y) for x, y in polygon]
        part.faces.append(Face([(x, y, front) for x, y in ring], (0.0, 0.0, 1.0),
                               [(x * per_metre, y * per_metre) for x, y in ring]))
        part.faces.append(Face([(x, y, back) for x, y in reversed(ring)], (0.0, 0.0, -1.0),
                               [(-x * per_metre, y * per_metre) for x, y in reversed(ring)]))
        along = 0.0
        for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]):
            length = math.hypot(x1 - x0, y1 - y0)
            normal = ((y1 - y0) / length, -(x1 - x0) / length, 0.0)
            points = [(x0, y0, front), (x0, y0, back), (x1, y1, back), (x1, y1, front)]
            uvs = [(along * per_metre, front * per_metre), (along * per_metre, back * per_metre),
                   ((along + length) * per_metre, back * per_metre), ((along + length) * per_metre, front * per_metre)]
            part.faces.append(Face(points, normal, uvs))
            along += length
        self.parts.append(part)
        return part

    def collide(self, centre, half_extents):
        """A collision box (the engine's BoxCollider), in the prop's space."""
        self.collision.append((tuple(centre), tuple(half_extents)))

    # ---------------------------------------------------------------- results

    def triangles(self, lod=0):
        return sum(len(face.points) - 2 for part in self.parts if lod in part.lods for face in part.faces)

    def bounds(self, lod=0):
        points = [p for part in self.parts if lod in part.lods for face in part.faces for p in face.points]
        low = tuple(min(p[i] for p in points) for i in range(3))
        high = tuple(max(p[i] for p in points) for i in range(3))
        return low, high

    def default_collision(self):
        """One box around the whole prop when the family names none."""
        if self.collision:
            return self.collision
        low, high = self.bounds(0)
        return [(tuple((low[i] + high[i]) / 2 for i in range(3)), tuple((high[i] - low[i]) / 2 for i in range(3)))]

    def primitives(self, lod=0):
        """Per material: (positions, normals, uvs, indices) with each face's own vertices (flat shading, or the
        face's vertex normals where it has them)."""
        out = {}
        for part in self.parts:
            if lod not in part.lods:
                continue
            positions, normals, uvs, indices = out.setdefault(part.material, ([], [], [], []))
            for face in part.faces:
                first = len(positions)
                for n, (point, uv) in enumerate(zip(face.points, face.uvs)):
                    positions.append(point)
                    normals.append(face.vertex_normals[n] if face.vertex_normals else face.normal)
                    uvs.append(uv)
                for n in range(1, len(face.points) - 1):
                    indices.extend((first, first + n, first + n + 1))
        return out
