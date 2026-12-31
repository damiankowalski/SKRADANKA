"""Makes the duel's light gauge (DemoProject/Assets/Hud/LightGauge.png, LightGaugeGlow.png): a brass case with a glass bulb and a tungsten coil,
modelled and lit in Blender. The coil's own light is traced once: how it falls off through the bulb, shines on the brass
and the plate behind, and stands in the glass a second and a third time. From that and a picture of the cold lamp come
FRAMES pictures, from out to white-hot, side by side in rows; Scripts/LightGem.lua fades from one to the next.

    Blender --background --python-exit-code 1 --python Tools/HudGen/light_gauge.py -- [--samples 512] [--out folder]

Needs no packages. Our own work: no picture, model or texture from outside goes into it."""
import argparse
import math
import sys
import tempfile
from pathlib import Path

import bpy
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT = 156, 84       # logical pixels, as LightGem.lua draws it
SCALE = 3                     # pixels of the picture to one of those
FRAMES, COLUMNS = 16, 4
COLD = 0.9                    # how much of the room's faint light the cold lamp is shown in
FAINTEST, BRIGHTEST = 0.03, 6.0  # the coil's strength in the first frame that burns and in the last
# The coil's colour by how hot it is: as a wire warms up, red, orange, yellow, nearly white (linear).
HEAT = ((0.0, (1.0, 0.045, 0.004)), (0.3, (1.0, 0.13, 0.012)), (0.55, (1.0, 0.30, 0.05)), (0.8, (1.0, 0.52, 0.17)), (1.0, (1.0, 0.68, 0.34)))


def material(name, color, metallic, roughness, bump=0.0):
    made = bpy.data.materials.new(name)
    made.use_nodes = True
    nodes, links = made.node_tree.nodes, made.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*color, 1)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    if bump:  # brushed and a little worn
        noise, height = nodes.new("ShaderNodeTexNoise"), nodes.new("ShaderNodeBump")
        noise.inputs["Scale"].default_value = 0.35
        noise.inputs["Detail"].default_value = 6
        height.inputs["Strength"].default_value = bump
        height.inputs["Distance"].default_value = 0.6
        links.new(noise.outputs["Fac"], height.inputs["Height"])
        links.new(height.outputs["Normal"], shader.inputs["Normal"])
    return made


def glass():
    """Clear glass that lets the coil's light out: a shadow ray goes straight through, the eye sees it bend and shine back."""
    made = bpy.data.materials.new("glass")
    made.use_nodes = True
    nodes, links = made.node_tree.nodes, made.node_tree.links
    nodes.clear()
    out, mix = nodes.new("ShaderNodeOutputMaterial"), nodes.new("ShaderNodeMixShader")
    clear, bent, path = nodes.new("ShaderNodeBsdfTransparent"), nodes.new("ShaderNodeBsdfGlass"), nodes.new("ShaderNodeLightPath")
    bent.inputs["IOR"].default_value = 1.5
    bent.inputs["Roughness"].default_value = 0.0
    links.new(path.outputs["Is Shadow Ray"], mix.inputs["Fac"])
    links.new(bent.outputs[0], mix.inputs[1])
    links.new(clear.outputs[0], mix.inputs[2])
    links.new(mix.outputs[0], out.inputs["Surface"])
    return made


def mesh(name, vertices, faces, made, smooth=True):
    data = bpy.data.meshes.new(name)
    data.from_pydata(vertices, [], faces)
    data.materials.append(made)
    for polygon in data.polygons:
        polygon.use_smooth = smooth
    thing = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(thing)
    return thing


def rounded(w, h, r, steps=8):
    """The outline of a rounded rectangle."""
    points = []
    for cx, cz, start in ((w / 2 - r, h / 2 - r, 0), (-w / 2 + r, h / 2 - r, 90), (-w / 2 + r, -h / 2 + r, 180), (w / 2 - r, -h / 2 + r, 270)):
        points += [(cx + r * math.cos(math.radians(start + 90 * k / steps)), cz + r * math.sin(math.radians(start + 90 * k / steps))) for k in range(steps + 1)]
    return points


def lofted(name, outlines, made, closed=False):
    """A skin over outlines of as many points each: ((points, y), ...)."""
    count = len(outlines[0][0])
    vertices = [(x, y, z) for points, y in outlines for x, z in points]
    faces = [(a * count + k, a * count + (k + 1) % count, (a + 1) * count + (k + 1) % count, (a + 1) * count + k)
             for a in range(len(outlines) - 1) for k in range(count)]
    if closed:
        faces.append(tuple(range((len(outlines) - 1) * count, len(outlines) * count)))
    return mesh(name, vertices, faces, made)


def turned(name, profile, made, steps=96):
    """A body turned round the x axis: profile ((x, radius), ...)."""
    vertices = [(x, r * math.cos(2 * math.pi * k / steps), r * math.sin(2 * math.pi * k / steps)) for x, r in profile for k in range(steps)]
    faces = [(a * steps + k, a * steps + (k + 1) % steps, (a + 1) * steps + (k + 1) % steps, (a + 1) * steps + k) for a in range(len(profile) - 1) for k in range(steps)]
    return mesh(name, vertices, faces, made)


def wire(name, points, radius, made):
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions, curve.bevel_depth, curve.bevel_resolution = "3D", radius, 4
    line = curve.splines.new("POLY")
    line.points.add(len(points) - 1)
    for point, at in zip(line.points, points):
        point.co = (*at, 1)
    curve.materials.append(made)
    thing = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(thing)
    return thing


def bulb(half, radius, inside):
    """A tube with round ends, its wall as thick as the two radii differ."""
    def shell(r):
        end = [(half + r * 0.62 * math.sin(a), r * math.cos(a)) for a in (math.pi / 2 * k / 14 for k in range(15))]
        return [(-x, max(d, 0.01)) for x, d in reversed(end)] + [(x, max(d, 0.01)) for x, d in end]
    return shell(radius), list(reversed(shell(inside)))


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    brass = material("brass", (0.58, 0.36, 0.12), 1.0, 0.33, 0.25)
    plate = material("plate", (0.40, 0.25, 0.10), 1.0, 0.42, 0.35)
    dark = material("dark", (0.10, 0.065, 0.03), 0.9, 0.5, 0.2)
    # The case: a bevelled frame with a deep well, and a plate at the bottom of it that takes the light.
    lofted("case", ((rounded(156, 84, 7), 6), (rounded(156, 84, 7), -5), (rounded(152, 80, 6), -8), (rounded(140, 68, 6), -8),
                    (rounded(136, 64, 6), -5.5), (rounded(134, 62, 6), 26)), brass)
    lofted("edge", ((rounded(153.5, 81.5, 6.5), -7.4), (rounded(151, 79, 6), -8.5), (rounded(149.5, 77.5, 5.5), -8.05)), dark)
    lofted("back", ((rounded(134.5, 62.5, 6), 26), (rounded(120, 48, 6), 28)), plate, closed=True)
    for x in (-73, 73):
        for z in (-37, 37):
            bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=2.6, location=(x, -8, z), scale=(1, 0.6, 1))
            bpy.context.object.data.materials.append(brass)
            bpy.ops.object.shade_smooth()
    outer, inner = bulb(46, 25, 23.6)
    for name, profile in (("bulb", outer), ("hollow", inner)):
        turned(name, profile, bpy.data.materials.get("glass") or glass())
    # What holds the bulb and the coil.
    for side in (-1, 1):
        cap = [(side * x, r) for x, r in ((70, 0.01), (70, 15), (61, 15), (60, 14), (58, 9), (50, 3.2), (49, 2.4), (49, 0.01))]
        turned(f"cap{side}", cap, brass)
    tungsten = material("tungsten", (0.16, 0.15, 0.145), 0.9, 0.45)
    turns, reach, radius = 8, 40.0, 10.5
    steps = turns * 48
    coil = [(-49, 0, 0), (-reach - 3, 0, 0)]
    for k in range(steps + 1):
        a, grown = 2 * math.pi * turns * k / steps, min(1.0, k / 20, (steps - k) / 20)
        coil.append((-reach + 2 * reach * k / steps, -radius * grown * math.cos(a), radius * grown * math.sin(a)))
    wire("coil", coil + [(reach + 3, 0, 0), (49, 0, 0)], 1.15, tungsten)
    return tungsten


def light(kind, position, energy, size, target=(0, 0, 0)):
    data = bpy.data.lights.new("light", kind)
    data.energy, data.shape, data.size = energy, "DISK", size
    thing = bpy.data.objects.new("light", data)
    thing.location = position
    bpy.context.collection.objects.link(thing)
    way = thing.constraints.new("TRACK_TO")
    aim = bpy.data.objects.new("aim", None)
    aim.location = target
    bpy.context.collection.objects.link(aim)
    way.target, way.track_axis, way.up_axis = aim, "TRACK_NEGATIVE_Z", "UP_Y"
    return thing


def render(samples, folder, name):
    scene = bpy.context.scene
    scene.render.filepath = str(Path(folder) / name)
    scene.cycles.samples = samples
    bpy.ops.render.render(write_still=True)
    picture = bpy.data.images.load(scene.render.filepath + ".exr")
    picture.colorspace_settings.name = "Non-Color"
    pixels = np.array(picture.pixels[:], dtype=np.float32).reshape(HEIGHT * SCALE, WIDTH * SCALE, 4)
    return pixels[::-1].astype(np.float64)


def studio():
    scene = bpy.context.scene
    camera = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    camera.data.type, camera.data.ortho_scale = "ORTHO", WIDTH
    camera.location, camera.rotation_euler = (0, -200, 0), (math.pi / 2, 0, 0)
    camera.data.clip_end = 1000
    scene.collection.objects.link(camera)
    scene.camera = camera
    scene.render.engine = "CYCLES"
    scene.render.resolution_x, scene.render.resolution_y, scene.render.resolution_percentage = WIDTH * SCALE, HEIGHT * SCALE, 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_mode = "RGBA"
    scene.view_settings.view_transform = "Raw"
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces, scene.cycles.transmission_bounces, scene.cycles.glossy_bounces = 24, 16, 12
    scene.cycles.caustics_reflective = scene.cycles.caustics_refractive = True
    scene.cycles.sample_clamp_indirect = 20
    scene.cycles.seed = 1
    scene.world = bpy.data.worlds.new("world")
    scene.world.use_nodes = True
    return scene.world.node_tree.nodes["Background"]


def blurred(picture, sigma):
    """A Gaussian blur; black beyond the edges."""
    reach = int(sigma * 3)
    kernel = np.exp(-0.5 * (np.arange(-reach, reach + 1) / sigma) ** 2)
    kernel /= kernel.sum()
    for axis in (0, 1):
        picture = np.apply_along_axis(lambda line: np.convolve(line, kernel, mode="same"), axis, picture)
    return picture


def heat(value):
    for (a, first), (b, second) in zip(HEAT, HEAT[1:]):
        if value <= b:
            t = (value - a) / (b - a)
            return np.array([p + (q - p) * t for p, q in zip(first, second)])
    return np.array(HEAT[-1][1])


def encoded(linear):
    linear = np.clip(linear, 0, 1)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)


def save(pixels, path):
    image = bpy.data.images.new(path.stem, pixels.shape[1], pixels.shape[0], alpha=True)
    image.colorspace_settings.name = "Non-Color"  # already encoded for a screen
    image.alpha_mode = "STRAIGHT"
    image.pixels = pixels[::-1].astype(np.float32).ravel()
    image.filepath_raw, image.file_format = str(path), "PNG"
    image.save()
    print("wrote", path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", type=int, default=512)
    parser.add_argument("--out", default=str(ROOT / "DemoProject" / "Assets" / "Hud"))
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    tungsten = build()
    world = studio()
    with tempfile.TemporaryDirectory() as folder:
        # Cold: a faint cool light from above, as from the night outside.
        world.inputs[0].default_value, world.inputs[1].default_value = (0.6, 0.75, 1.0, 1), 0.035
        lamps = [light("AREA", (-90, -160, 130), 42000, 60), light("AREA", (120, -120, -60), 6000, 90)]
        cold = render(args.samples, folder, "cold")
        # Only the coil.
        for lamp in lamps:
            lamp.hide_render = True
        world.inputs[1].default_value = 0.0
        shader = tungsten.node_tree.nodes["Principled BSDF"]
        shader.inputs["Emission Color"].default_value, shader.inputs["Emission Strength"].default_value = (1, 1, 1, 1), 10.0
        hot = render(args.samples * 2, folder, "hot")
    alpha = np.clip(cold[..., 3:4], 0, 1)
    cold, hot = cold[..., :3], hot[..., :3]
    # What shines blinds a little: light spreads round it in the eye.
    shone = np.minimum(hot, 12.0)
    hot = hot + 0.10 * blurred(shone, 3 * SCALE) + 0.05 * blurred(shone, 9 * SCALE)
    rows = FRAMES // COLUMNS
    sheet = np.zeros((rows * HEIGHT * SCALE, COLUMNS * WIDTH * SCALE, 4))
    for frame in range(FRAMES):
        value = frame / (FRAMES - 1)
        strength = 0.0 if frame == 0 else FAINTEST * (BRIGHTEST / FAINTEST) ** ((frame - 1) / (FRAMES - 2))
        picture = encoded(1 - np.exp(-(cold * COLD + hot * heat(value) * strength)))
        y, x = frame // COLUMNS * HEIGHT * SCALE, frame % COLUMNS * WIDTH * SCALE
        sheet[y:y + HEIGHT * SCALE, x:x + WIDTH * SCALE] = np.concatenate([picture, alpha], axis=2)
    save(sheet, Path(args.out) / "LightGauge.png")
    # The light it throws round itself on the screen: white, its strength in the alpha, gone at the picture's edge.
    v, u = np.mgrid[-1:1:128j, -1:1:128j]
    far = np.clip(np.sqrt(u * u + v * v), 0, 1)
    save(np.stack([np.ones_like(far)] * 3 + [(1 - far) ** 2 * (1 + 2 * far)], axis=2), Path(args.out) / "LightGaugeGlow.png")


main()
