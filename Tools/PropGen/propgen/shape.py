"""Curved shapes for families that need no Blender: free faces, carved solids (a skull) and rough ones (rock).

A carved solid is a signed distance function (`ellipsoid`, `join`, `cut`) seen from a point inside it: `carve` sends a
ray from there in every direction of a sphere's grid and puts a vertex where it leaves the solid, shaded by the
function's gradient, so a hollow (an eye socket) is really hollow. Standard library only, the same bytes every run.
"""

import math

from .mesh import Face, Part, add, cross, dot, normalize, scale, sub


def part(prop, material, lods, name):
    new = Part(material, lods, name)
    prop.parts.append(new)
    return new


def face(target, points, normal, uvs, normals=None):
    """Adds a planar face, turned so that it winds the way `normal` points; a sliver without area is left out."""
    points = [tuple(round(c, 6) for c in p) for p in points]  # the same on every platform's libm
    kept = [n for n in range(len(points)) if math.dist(points[n], points[n - 1]) > 1e-6]
    if len(kept) < 3:
        return
    points, uvs = [points[n] for n in kept], [uvs[n] for n in kept]
    normals = [normals[n] for n in kept] if normals else None
    area = (0.0, 0.0, 0.0)
    for n in range(1, len(points) - 1):
        area = add(area, cross(sub(points[n], points[0]), sub(points[n + 1], points[0])))
    if dot(area, area) < 1e-14:
        return
    if dot(area, normal) < 0:
        points, uvs = points[::-1], uvs[::-1]
        normals = normals[::-1] if normals else None
        area = scale(area, -1.0)
    target.faces.append(Face(points, normalize(area), uvs, normals))


# ------------------------------------------------------------------------------------------------ carved solids

def ellipsoid(p, centre, radii):
    q = [(p[i] - centre[i]) / radii[i] for i in range(3)]
    return (math.sqrt(sum(c * c for c in q)) - 1.0) * min(radii)


def join(a, b, soft):
    """The union of two distances, its seam rounded over `soft` metres."""
    h = max(soft - abs(a - b), 0.0) / soft
    return min(a, b) - h * h * soft / 4


def cut(a, b, soft):
    """`a` with `b` taken out of it, the edge rounded over `soft` metres."""
    return -join(-a, b, soft)


def gradient(solid, p, step=0.0015):
    return normalize(tuple(solid(tuple(p[j] + (step if j == i else 0) for j in range(3)))
                           - solid(tuple(p[j] - (step if j == i else 0) for j in range(3))) for i in range(3)))


def leave(solid, centre, direction, reach):
    """Where a ray from `centre` inside the solid first leaves it."""
    low, high = 0.0, reach
    for n in range(1, 41):
        if solid(add(centre, scale(direction, reach * n / 40))) > 0:
            low, high = reach * (n - 1) / 40, reach * n / 40
            break
    for _ in range(14):
        middle = (low + high) / 2
        low, high = (low, middle) if solid(add(centre, scale(direction, middle))) > 0 else (middle, high)
    return add(centre, scale(direction, (low + high) / 2))


def carve(prop, solid, centre, reach, rings, sides, material, lods, name, place=lambda p: p, turn=lambda n: n, bunch=0.0):
    """The surface of `solid` as seen from `centre`, `reach` metres at most, in `rings` x `sides`; `bunch` (0..0.5) crowds
    the sides towards -Z, where a face is; `place` and `turn` move points and normals into the prop."""
    grid = []
    for r in range(rings + 1):
        polar = math.pi * r / rings
        row = []
        for s in range(sides):
            t = 2 * math.pi * s / sides
            around = t - bunch * math.sin(t)  # t = 0 looks along -Z
            row.append(leave(solid, centre, (math.sin(polar) * math.sin(around), -math.cos(polar), -math.sin(polar) * math.cos(around)),
                             reach))
        grid.append(row + [row[0]])
    target = part(prop, material, lods, name)
    for r in range(rings):
        for s in range(sides):
            corners = [grid[r][s], grid[r][s + 1], grid[r + 1][s + 1], grid[r + 1][s]]
            for triangle in ((0, 1, 2), (0, 2, 3)):
                _solid_face(target, solid, centre, [corners[n] for n in triangle], place, turn)


def patch(prop, solid, centre, reach, outline, material, lods, name, place=lambda p: p, turn=lambda n: n, proud=0.0007,
          fine=True):
    """A patch of another material lying on a carved solid (an eye socket's dark): `outline` are points near its surface,
    each moved onto it as seen from `centre` and `proud` metres off it, so the patch's edge is clean whatever the grid.
    `fine` follows a round surface with a second ring inside."""
    target = part(prop, material, lods, name)
    middle = scale((sum(p[0] for p in outline), sum(p[1] for p in outline), sum(p[2] for p in outline)), 1 / len(outline))

    def lay(p):
        p = leave(solid, centre, normalize(sub(p, centre)), reach)
        return add(p, scale(gradient(solid, p), proud))

    ring, inner = [lay(p) for p in outline], [lay(scale(add(p, middle), 0.5)) for p in outline]
    hub = lay(middle)
    for n in range(len(ring)):
        m = (n + 1) % len(ring)
        for points in (([ring[n], ring[m], inner[m]], [ring[n], inner[m], inner[n]], [inner[n], inner[m], hub]) if fine
                       else ([ring[n], ring[m], hub],)):
            _solid_face(target, solid, centre, points, place, turn)


def _solid_face(target, solid, centre, points, place, turn):
    outward = sub(scale(add(add(points[0], points[1]), points[2]), 1 / 3), centre)
    flat = normalize(cross(sub(points[1], points[0]), sub(points[2], points[0])))
    if dot(flat, outward) < 0:
        flat = scale(flat, -1.0)
    normals = [gradient(solid, p) for p in points]
    face(target, [place(p) for p in points], turn(flat), [(p[0], p[1]) for p in points],
         [turn(n if dot(n, flat) > 0.05 else flat) for n in normals])


# ------------------------------------------------------------------------------------------------ rough shapes

def noise(p, seed=0):
    """Smooth value noise, -1..1, a cell a unit."""
    base = [math.floor(c) for c in p]
    f = [c - b for c, b in zip(p, base)]
    f = [t * t * (3 - 2 * t) for t in f]
    total = 0.0
    for corner in range(8):
        offset = [(corner >> i) & 1 for i in range(3)]
        n = (base[0] + offset[0]) * 374761393 + (base[1] + offset[1]) * 668265263 + (base[2] + offset[2]) * 1440662683 + seed * 1013
        n = ((n & 0xFFFFFFFF) ^ ((n & 0xFFFFFFFF) >> 13)) * 1274126177 & 0xFFFFFFFF
        value = ((n ^ (n >> 16)) & 0xFFFF) / 32767.5 - 1.0
        weight = 1.0
        for i in range(3):
            weight *= f[i] if offset[i] else 1.0 - f[i]
        total += value * weight
    return total


def boulder(prop, centre, radii, seed, rings, sides, material, lods, per_metre=1.0, rough=0.35, floor=None):
    """A rough stone: an ellipsoid pushed in and out by noise, its facets flat; nothing below `floor`."""
    target = part(prop, material, lods, "stone")
    grid = []
    for r in range(rings + 1):
        polar = math.pi * r / rings
        row = []
        for s in range(sides):
            a = 2 * math.pi * s / sides
            d = (math.sin(polar) * math.cos(a), -math.cos(polar), math.sin(polar) * math.sin(a))
            size = 1.0 + rough * noise(add(scale(d, 1.7), (seed * 3.1, seed * 1.7, seed * 0.9)), seed)
            p = [centre[i] + radii[i] * d[i] * size for i in range(3)]
            if floor is not None:
                p[1] = max(p[1], floor)
            row.append(tuple(p))
        grid.append(row + [row[0]])
    for r in range(rings):
        for s in range(sides):
            quad = [grid[r][s], grid[r][s + 1], grid[r + 1][s + 1], grid[r + 1][s]]
            for triangle in ((0, 1, 2), (0, 2, 3)):
                points = [quad[n] for n in triangle]
                outward = sub(scale(add(add(points[0], points[1]), points[2]), 1 / 3), centre)
                normal = cross(sub(points[1], points[0]), sub(points[2], points[0]))
                axis = max(range(3), key=lambda i: abs(normal[i]))
                u, v = {0: (2, 1), 1: (0, 2), 2: (0, 1)}[axis]
                face(target, points, normal if dot(normal, outward) > 0 else scale(normal, -1.0),
                     [(p[u] * per_metre, p[v] * per_metre) for p in points])


def rod(prop, path, radii, sides, material, lods, name="rod", per_metre=1.0):
    """A round rod along `path` with a radius per point (a bone, a root), shaded round, its ends closed."""
    target = part(prop, material, lods, name)
    rings, length, along = [], 0.0, [0.0]
    normal = None
    for n, p in enumerate(path):
        t = normalize(sub(path[min(n + 1, len(path) - 1)], path[max(n - 1, 0)]))
        if normal is None:
            normal = normalize(cross(t, (0, 1, 0) if abs(t[1]) < 0.9 else (1, 0, 0)))
        else:
            normal = normalize(sub(normal, scale(t, dot(normal, t))))
            length += math.dist(p, path[n - 1])
            along.append(length)
        side = cross(t, normal)
        rings.append([(add(p, scale(d, radii[n])), d) for d in
                      (add(scale(normal, math.cos(2 * math.pi * k / sides)), scale(side, math.sin(2 * math.pi * k / sides)))
                       for k in range(sides + 1))])
    for n in range(len(path) - 1):
        for k in range(sides):
            four = [rings[n][k], rings[n][k + 1], rings[n + 1][k + 1], rings[n + 1][k]]
            around = 2 * math.pi * max(radii) / sides
            uvs = [(k * around, along[n]), ((k + 1) * around, along[n]), ((k + 1) * around, along[n + 1]), (k * around, along[n + 1])]
            face(target, [p for p, _ in four], add(four[0][1], four[1][1]), [(u * per_metre, v * per_metre) for u, v in uvs],
                 [d for _, d in four])
    for ring, normal_out in ((rings[0], sub(path[0], path[1])), (rings[-1], sub(path[-1], path[-2]))):
        face(target, [p for p, _ in ring[:-1]], normal_out, [(p[0] * per_metre, p[2] * per_metre) for p, _ in ring[:-1]])
