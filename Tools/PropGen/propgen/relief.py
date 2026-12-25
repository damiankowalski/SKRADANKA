"""Stone with real relief, inside Blender: a surface sampled every couple of centimetres is pushed into itself by its
texture's own height map (the metallic-roughness sheet's red channel, 1 the stone's face), then thinned out by Blender's
Decimate, which leaves the triangles where the stones' edges are and few on their faces.

Everything goes inwards, never out of the wall: what collides (a plain box) lies on the stones' faces. A surface runs on a
few centimetres behind the one it meets, so no crack opens between them; where it ends in the open (an arch's edge) its
relief fades out. Needs numpy, which Blender brings.
"""

from pathlib import Path

import bpy
import numpy as np
from mathutils.kdtree import KDTree

ASSETS = Path(__file__).resolve().parents[3] / "DemoProject" / "Assets"
FACE = 88        # the percentile of the heights that counts as a stone's face
SHADE = 0.6      # how far the shading follows the new shape; the normal map, drawn over it, holds the same relief
_heights = {}


def height_map(path):
    """The sheet's heights, row 0 the image's top (glTF's v = 0), 1 at the stones' faces; softened to about 5 mm."""
    if path not in _heights:
        image = bpy.data.images.load(str(ASSETS / path))
        image.colorspace_settings.name = "Non-Color"
        pixels = np.empty(len(image.pixels), dtype=np.float32)
        image.pixels.foreach_get(pixels)
        h = pixels.reshape(image.size[1], image.size[0], image.channels)[::-1, :, 0].astype(np.float64)
        for _ in range(3):
            for axis in (0, 1):
                h = (np.roll(h, 2, axis) + np.roll(h, 1, axis) + h + np.roll(h, -1, axis) + np.roll(h, -2, axis)) / 5
        _heights[path] = np.clip(h / np.percentile(h, FACE), 0.0, 1.0)
    return _heights[path]


def sample(h, u, v):
    """Bilinear, repeating."""
    rows, columns = h.shape
    x, y = u * columns - 0.5, v * rows - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - x0, y - y0
    x0, x1, y0, y1 = x0 % columns, (x0 + 1) % columns, y0 % rows, (y0 + 1) % rows
    return (h[y0, x0] * (1 - fx) + h[y0, x1] * fx) * (1 - fy) + (h[y1, x0] * (1 - fx) + h[y1, x1] * fx) * fy


def smooth(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3 - 2 * x)


class Relief:
    """Collects the sheets of one material, then cuts them down to the triangles asked for."""

    def __init__(self, kit, material, depth):
        spec = kit.materials[material]
        self.kit, self.material, self.depth = kit, material, depth
        self.metres = spec.get("metres_per_repeat", 1.0)
        self.heights = height_map(spec["metallic_roughness"])
        self.points, self.normals, self.uvs, self.faces, self.count = [], [], [], [], 0

    def sheet(self, points, normals, uv, fade=1.0, sink=0.0):
        """A grid of points [rows, columns, 3] with the normals they face along and texture places in metres; `fade` (0..1)
        scales the relief, `sink` pushes a point in by so many metres more."""
        rows, columns = points.shape[:2]
        uv = uv / self.metres
        low = 1.0 - sample(self.heights, uv[..., 0], uv[..., 1])
        moved = points - normals * (self.depth * low * fade + sink)[..., None]
        index = np.arange(rows * columns).reshape(rows, columns) + self.count
        a, b, c, d = index[:-1, :-1].ravel(), index[:-1, 1:].ravel(), index[1:, 1:].ravel(), index[1:, :-1].ravel()
        triangles = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])
        flat = moved.reshape(-1, 3)
        shift = index.min()
        corners = flat[triangles - shift]
        area = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
        triangles, area = triangles[np.linalg.norm(area, axis=1) > 1e-10], area[np.linalg.norm(area, axis=1) > 1e-10]
        if np.sum(area * normals.reshape(-1, 3)[triangles[:, 0] - shift]) < 0:
            triangles = triangles[:, ::-1]
        self.points.append(flat)
        self.normals.append(np.broadcast_to(normals, points.shape).reshape(-1, 3))
        self.uvs.append(uv.reshape(-1, 2))
        self.faces.append(triangles)
        self.count += rows * columns

    def cut(self, triangles, name):
        """Adds the relief to the prop: `triangles` for each level of detail."""
        points, normals = np.concatenate(self.points), np.concatenate(self.normals)
        uvs, faces = np.concatenate(self.uvs), np.concatenate(self.faces)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(points.tolist(), [], faces.tolist())
        layer = mesh.uv_layers.new(name="UV")
        loops = np.empty(len(mesh.loops), dtype=np.int32)
        mesh.loops.foreach_get("vertex_index", loops)
        layer.data.foreach_set("uv", uvs[loops].astype(np.float32).ravel())
        thing = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(thing)
        near = KDTree(len(points))
        for i, p in enumerate(points):
            near.insert(p, i)
        near.balance()
        thin = thing.modifiers.new("thin", "DECIMATE")
        for lod, wanted in enumerate(triangles):
            thin.ratio = min(1.0, wanted / len(faces))
            made = thing.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
            self._hand_over(made, normals, near, lod, name)
            thing.to_mesh_clear()
        bpy.data.objects.remove(thing)
        bpy.data.meshes.remove(mesh)

    def _hand_over(self, made, normals, near, lod, name):
        shading = []
        for vertex in made.vertices:
            base = normals[near.find(vertex.co)[1]]
            n = base * (1 - SHADE) + np.array(vertex.normal) * SHADE
            shading.append((n / (np.linalg.norm(n) or 1.0)))
        layer, faces = made.uv_layers[0].data, []
        for face in made.polygons:
            corners = np.round([tuple(made.vertices[v].co) for v in face.vertices], 5)
            normal = np.cross(corners[1] - corners[0], corners[2] - corners[0])
            size = float(np.linalg.norm(normal))
            if size < 1e-8:
                continue  # a sliver without area
            normal = normal / size
            own = [shading[v] if float(np.dot(shading[v], normal)) > 0.02 else normal for v in face.vertices]
            faces.append({"points": [[round(float(c), 5) for c in p] for p in corners], "normal": [round(float(c), 4) for c in normal],
                          "uvs": [[round(c, 5) for c in layer[l].uv] for l in face.loop_indices],
                          "normals": [[round(float(c), 3) for c in n] for n in own]})
        self.kit.parts.append({"material": self.material, "lods": [lod], "name": name, "faces": faces})
