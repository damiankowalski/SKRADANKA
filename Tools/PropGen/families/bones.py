"""Bones for the catacombs: a skull (no jaw: they fall off, and ossuaries stack them without), a long bone, a heap, and
what the ossuaries are furnished with: a niche's two ledges of skulls over stacked long bones, and a stone shelf of
skulls. A skull is carved from one solid (propgen/shape.py): the brow, the cheekbones, the sockets and the nose are its
real shape, the hollows dark patches lying on it. It faces -Z and stands on its base."""

import math

from propgen import shape
from propgen.mesh import add, apply, rotation

FAMILY = "bones"
BUDGET = "hero"
KIT = ("shape.py",)  # the parts of propgen it builds with besides mesh.py
VARIANTS = {
    "skull": {"kind": "skull"},
    "skull_side": {"kind": "skull_side"},
    "long": {"kind": "long"},
    "skull_old": {"kind": "skull_old"},
    "long_old": {"kind": "long_old"},
    "heap": {"kind": "heap"},
    "niche": {"kind": "niche"},
    "shelf": {"kind": "shelf"},
}

FULL = ((22, 30), (12, 16), (6, 8))
PACKED = ((9, 13), (6, 8), (3, 5))   # many together, seen from a step away
CENTRE = (0, 0.09, -0.012)           # inside the braincase, from where the surface is seen


def skull_solid(p):
    x = (abs(p[0]), p[1], p[2])  # a face is the same on both sides
    s = shape.ellipsoid(x, (0, 0.124, 0.014), (0.071, 0.067, 0.090))                     # the braincase
    s = shape.join(s, shape.ellipsoid(x, (0, 0.110, -0.044), (0.056, 0.038, 0.034)), 0.03)    # the forehead
    s = shape.join(s, shape.ellipsoid(x, (0.030, 0.100, -0.066), (0.026, 0.010, 0.013)), 0.02)  # the brow ridge
    s = shape.join(s, shape.ellipsoid(x, (0, 0.072, -0.050), (0.046, 0.034, 0.026)), 0.02)    # the middle of the face
    s = shape.join(s, shape.ellipsoid(x, (0, 0.026, -0.046), (0.034, 0.034, 0.030)), 0.018)   # the upper jaw
    s = shape.join(s, shape.ellipsoid(x, (0.047, 0.060, -0.046), (0.018, 0.013, 0.024)), 0.014)  # the cheekbones
    s = shape.join(s, shape.ellipsoid(x, (0.060, 0.062, -0.008), (0.008, 0.008, 0.036)), 0.01)   # towards the ear
    s = shape.join(s, shape.ellipsoid(x, (0, 0.050, 0.030), (0.046, 0.034, 0.052)), 0.03)     # the skull's base
    s = shape.cut(s, shape.ellipsoid(x, (0.080, 0.094, -0.036), (0.020, 0.024, 0.028)), 0.02)  # the temples
    s = shape.cut(s, shape.ellipsoid(x, (0.029, 0.080, -0.092), (0.018, 0.016, 0.022)), 0.012)  # the sockets, shallow
    return max(s, 0.004 - p[1])  # it stands on its teeth


def outline(middle, width, height, count, square=0.0, lean=0.0):
    """An eye socket's or a nose's edge before the face: an ellipse, squared by `square`, its outer end lower by `lean`."""
    points = []
    for n in range(count):
        a = 2 * math.pi * n / count
        c, s = math.cos(a), math.sin(a)
        grow = 1 + square * abs(math.sin(2 * a))
        points.append((middle[0] + width * c * grow, middle[1] + height * s * grow - lean * c * (1 if middle[0] > 0 else -1), middle[2]))
    return points


def skull_worn(p):
    """The same skull to look at closely: deep sockets, a nose, a cracked and uneven crown."""
    x = (abs(p[0]), p[1], p[2])
    s = skull_solid(p)
    s = shape.cut(s, shape.ellipsoid(x, (0.030, 0.081, -0.086), (0.0185, 0.0165, 0.038)), 0.005)
    s = shape.cut(s, shape.ellipsoid(x, (0.0, 0.055, -0.088), (0.0095, 0.014, 0.026)), 0.003)
    s = shape.cut(s, shape.ellipsoid(x, (0.036, 0.040, -0.078), (0.014, 0.010, 0.014)), 0.008)  # hollow cheeks
    seam = abs(p[0] - 0.007 * math.sin(p[2] * 130) - 0.004 * math.sin(p[2] * 290))  # the seam over the crown
    if p[1] > 0.14:
        s += 0.0022 * max(0.0, 1 - seam / 0.003)
    return s + 0.0011 * math.sin(p[0] * 95 + 1) * math.sin(p[1] * 110) * math.sin(p[2] * 88)


def skull(prop, detail, lods, at=(0, 0, 0), yaw=0.0, tilt=0.0, roll=0.0, size=1.0, solid=skull_solid, material="bone"):
    m = rotation((tilt, yaw, roll))

    def place(p):
        return add(at, apply(m, tuple(c * size for c in (p[0], p[1] - 0.004, p[2]))))

    def turn(n):
        return apply(m, n)

    rings, sides = detail
    shape.carve(prop, solid, CENTRE, 0.16, rings, sides, material, lods, "skull", place, turn, bunch=0.45)
    if rings < 6:  # far away: the sockets as two dark flecks
        count, proud = 4, 0.006
    else:
        count, proud = (14, 0.0009) if rings > 12 else (8, 0.0035 if rings > 8 else 0.005)

    def dark(edge):
        shape.patch(prop, solid, CENTRE, 0.16, edge, "bone_dark", lods, "hollow", place, turn, proud, fine=rings > 12)

    deep = solid is skull_worn and rings > 20  # its sockets are real, and dark but for their rims
    for x in (-0.029, 0.029):
        dark(outline((x, 0.082, -0.085), *((0.0175, 0.0155) if deep else (0.0195, 0.0175)), count, 0.10, 0.0025))
    if rings >= 6:
        dark([(0, 0.071, -0.085), (-0.006, 0.060, -0.085), (-0.0105, 0.048, -0.085), (-0.004, 0.0455, -0.085), (0, 0.049, -0.085),
              (0.004, 0.0455, -0.085), (0.0105, 0.048, -0.085), (0.006, 0.060, -0.085)])
    if rings > 12:  # the gaps between the teeth
        for n in range(-3, 4):
            x = n * 0.0075
            dark([(x - 0.0007, 0.0065, -0.08), (x + 0.0007, 0.0065, -0.08), (x + 0.0004, 0.019, -0.08), (x - 0.0004, 0.019, -0.08)])


def long_bone(prop, start, end, lods, sides, thick=0.013, material="bone"):
    """A thigh bone: a slim shaft that flares into two knuckles at each end."""
    steps = ((0.0, 1.2), (0.03, 1.9), (0.08, 1.75), (0.18, 1.05), (0.5, 0.9), (0.82, 1.05), (0.92, 1.75), (0.97, 1.9), (1.0, 1.2))
    if sides < 6:
        steps = ((0.0, 1.7), (0.18, 1.0), (0.82, 1.0), (1.0, 1.7))
    shape.rod(prop, [tuple(start[i] + (end[i] - start[i]) * t for i in range(3)) for t, _ in steps], [thick * r for _, r in steps],
              sides, material, lods, "bone")


def bone_ends(prop, width, y0, rows, z0, z1, lod):
    """Long bones stacked like firewood, seen from their ends."""
    pitch = 0.058
    if lod == 2:
        prop.box((0, y0 + rows * pitch / 2, (z0 + z1) / 2), (width, rows * pitch, z1 - z0), "bone", lods=(2,), name="stack")
        return
    count = int(width / pitch)
    for row in range(rows):
        shifted = row % 2
        for n in range(count - shifted):
            x = (n - (count - 1 - shifted) / 2) * pitch
            y = y0 + 0.029 + row * pitch * 0.92
            front = z0 + 0.012 * prop.random.random()
            sides = 5 if lod == 0 else 4
            steps = ((0.0, 0.6), (0.014, 0.98), (0.07, 0.6)) if lod == 0 and width < 1 else ((0.0, 0.85), (0.05, 0.6))
            shape.rod(prop, [(x, y, front + d) for d, _ in steps], [0.029 * r for _, r in steps], sides, "bone", (lod,), "end")
    # What lies behind the ends is dark.
    prop.box((0, y0 + rows * pitch / 2, z0 + 0.1), (width, rows * pitch, 0.01), "bone_dark", lods=(lod,), name="behind")


def row_of_skulls(prop, count, pitch, y, z, lod):
    for n in range(count):
        r = prop.random
        yaw, roll, size = r.uniform(-16, 16), r.uniform(-5, 5), r.uniform(0.92, 1.03)
        x = (n - (count - 1) / 2) * pitch
        skull(prop, PACKED[lod], (lod,), (x, y, z + r.uniform(-0.008, 0.008)), yaw, 0, roll, size)


def build(prop, kind):
    for lod in range(3):
        seed = prop.random.getstate()
        if kind == "skull":
            skull(prop, FULL[lod], (lod,))
        elif kind == "skull_old":
            skull(prop, ((44, 64), (16, 22), (6, 8))[lod], (lod,), solid=skull_worn, material="bone_old")
        elif kind == "long_old":
            long_bone(prop, (-0.21, 0.025, 0), (0.21, 0.025, 0), (lod,), (16, 8, 4)[lod], material="bone_old")
        elif kind == "skull_side":  # fallen on its cheek, the nose up a little
            skull(prop, FULL[lod], (lod,), (0.07, 0.0601, -0.03), yaw=20, roll=82)
        elif kind == "long":
            long_bone(prop, (-0.21, 0.025, 0), (0.21, 0.025, 0), (lod,), (10, 6, 4)[lod])
        elif kind == "heap":
            for n in range((16, 12, 5)[lod]):
                a, x, z = prop.random.uniform(0, math.pi), prop.random.uniform(-0.2, 0.2), prop.random.uniform(-0.13, 0.13)
                y = 0.026 + 0.14 * max(0.0, 1 - math.hypot(x / 0.3, z / 0.2)) * (n % 4) / 3
                dx, dz, lift = 0.19 * math.cos(a), 0.19 * math.sin(a), prop.random.uniform(0, 0.03)
                long_bone(prop, (x - dx, y, z - dz), (x + dx, y + lift, z + dz), (lod,), (8, 6, 4)[lod])
            for x, y, z, yaw, tilt in ((-0.14, 0.05, -0.1, 25, -8), (0.13, 0.045, -0.07, -30, 6), (0.01, 0.14, 0.03, 5, -12)):
                skull(prop, PACKED[lod], (lod,), (x, y, z), yaw, tilt)
        elif kind == "niche":
            for y in (0.46, 0.92):
                prop.box((0, y, 0), (0.69, 0.08, 0.32), "stone_dark", lods=(lod,), name="ledge")
                row_of_skulls(prop, 4, 0.166, y + 0.04, 0.02, lod)
            bone_ends(prop, 0.67, 0.0, 7, -0.1, 0.14, lod)
        else:
            w, h, d = 1.6, 2.0, 0.6
            for x in (-w / 2 + 0.06, w / 2 - 0.06):
                prop.box((x, h / 2, 0), (0.12, h, d), "dressed_grey", lods=(lod,), name="side", aligned=True)
            prop.box((0, h / 2, d / 2 - 0.03), (w - 0.24, h, 0.06), "stone_dark", lods=(lod,), name="back", aligned=True)
            for y in (0.06, 0.56, 1.0, 1.44, 1.94):
                prop.box((0, y, -0.03), (w - 0.24, 0.12, d - 0.06), "dressed_grey", lods=(lod,), name="board", aligned=True)
            bone_ends(prop, w - 0.3, 0.12, 6, -0.22, 0.2, lod)
            for y in (0.62, 1.06, 1.5):
                row_of_skulls(prop, 8, 0.166, y, -0.12, lod)
                if lod < 2:  # a second row behind and higher, seen between the first one's crowns
                    for n in range(7):
                        skull(prop, PACKED[1] if lod == 0 else PACKED[2], (lod,), ((n - 3) * 0.166, y + 0.09, 0.09), prop.random.uniform(-14, 14))
        if lod < 2:
            prop.random.setstate(seed)
    if kind == "shelf":
        prop.collide((0, 1.0, 0), (0.8, 1.0, 0.3))
    if kind == "niche":
        prop.collide((0, 0.5, 0), (0.345, 0.5, 0.16))
