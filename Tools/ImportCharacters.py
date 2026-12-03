"""Builds the demo characters from Quaternius's free packs (CC0) in Blender: an outfit, the head of a base body, hair
and the clips of the Universal Animation Library, one GLB per file in DemoProject/Assets/Models/Characters.

    python Tools/ImportCharacters.py <packs> [--blender <path to Blender>]

<packs> is the folder the four free packs are unpacked in (any layout under it; files are found by name):
Universal Base Characters, Modular Character Outfits - Fantasy, Universal Animation Library 1 and 2 (the
"Standard" downloads from quaternius.com / itch.io). Blender 4.5 LTS runs in the background (default: the
application's usual place on macOS and Windows, or $BLENDER). See DemoProject/Assets/Models/Characters/README.md.

What it does, per file:

* the outfit's meshes on its 65-bone rig (Unreal names: pelvis, spine_01..03, Head, upperarm_l...), without the parts
  the file does not carry; the base body cut down to its head (the vertices weighted to Head and neck_01), its eyes
  and eyebrows; hair styles rigged to the head bone (Female.glb: the female body's head, its brows and its hair). Mesh nodes are named so characters pick parts with
  MeshComponent.HiddenNodes (Tools/BuildDemoProject.py);
* recolours the outfit's green cloth (the thief's umber with a black hood, the watch's livery), dulls the thief's
  leather and buckles and tints the hair, which the pack leaves white for tinting; textures are scaled down (outfits
  1024, skin and hair 512) and stored as JPEG, except textures with alpha;
* face shapes (shape keys, glTF morph targets; MeshComponent.Shapes in the engine): FACE_SHAPES, offset fields around
  the head's landmarks (nose, chin, eyes) on every part of the head, beard and hood included (positions only:
  the offsets are millimetres, the normals stay);
* material variants (glTF KHR_materials_variants, MeshComponent.Variant in the engine): other colourings of the same
  file, each a recoloured copy of the outfits' and hair's colour textures (VARIANT in CHARACTERS), added to the
  exported file by add_material_variants;
* the thief's cloak (add_cloak): modelled around the figure in the idle, skinned to the spine, clavicles, pelvis and
  thighs, moved back to the rest pose; it moves with the body and does not flutter;
* the clips in CLIPS under the game's names, plus three it authors: Look_Around (the idle with a slow head-and-chest
  sweep), Death_Pose (the death's last frame, held) and Run (the jog with a shorter stride, RUN_STRIDE). Scripts/AI/Clips.lua is written with each clip's ground speed
  (measured from the feet), which the scripts scale playback by.

The Blender part runs inside Blender (this same file); the rest is the Python standard library.
"""

import copy
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "DemoProject" / "Assets" / "Models" / "Characters"
CLIPS_LUA = ROOT / "DemoProject" / "Assets" / "Scripts" / "AI" / "Clips.lua"
BLENDER_PLACES = ["/Applications/Blender.app/Contents/MacOS/Blender",
                  r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe"]

# Game name -> the library's clip. Loops are played looping by the scripts; the rest once.
CLIPS = {
    "Idle": "Idle_Loop",
    "Walk": "Walk_Loop",
    "Walk_Formal": "Walk_Formal_Loop",   # the watch's patrol
    "Jog": "Jog_Fwd_Loop",
    "Sprint": "Sprint_Loop",
    "Crouch_Idle": "Crouch_Idle_Loop",
    "Crouch_Walk": "Crouch_Fwd_Loop",
    "Jump": "Jump_Loop",
    "Jump_Start": "Jump_Start",
    "Jump_Land": "Jump_Land",
    "Death": "Death01",
    "Interact": "Interact",
    "Catch": "Punch_Cross",              # a guard seizing the thief
    "Takedown": "Punch_Jab",             # the thief knocking someone out from behind
    "Shoot": "Pistol_Shoot",             # the hand crossbow
    "Idle_Lantern": "Idle_Lantern_Loop",
    "Idle_Torch": "Idle_Torch_Loop",
    "Idle_FoldArms": "Idle_FoldArms_Loop",
    "Idle_Talking": "Idle_Talking_Loop",
    "Walk_Carry": "Walk_Carry_Loop",
    "Sitting_Enter": "Sitting_Enter",
    "Sitting_Idle": "Sitting_Idle_Loop",
    "Sitting_Exit": "Sitting_Exit",
    "PickUp": "PickUp_Table",
    "Chest_Open": "Chest_Open",
    "Fixing_Kneeling": "Fixing_Kneeling",
    "Throw": "OverhandThrow",
    "ClimbUp": "ClimbUp_1m",
    "Roll": "Roll",
    "Hit_Chest": "Hit_Chest",
    "Hit_Head": "Hit_Head",
    "Sword_Idle": "Sword_Idle",
    "Sword_Attack": "Sword_Attack",
}
MOVING = {"Walk", "Walk_Formal", "Run", "Jog", "Sprint", "Crouch_Walk", "Walk_Carry"}  # clips whose ground speed counts
# Run: the jog with a shorter stride (the owner, 2026-12-02: the jog looks like a sprint). Each bone's swing about its
# mean pose over the cycle is scaled by the first factor whose name starts its name; the rest swing as in the jog.
RUN_STRIDE = (("thigh", 0.8), ("calf", 0.6), ("foot", 0.7), ("ball", 0.7), ("clavicle", 0.6), ("upperarm", 0.55),
              ("lowerarm", 0.55), ("hand", 0.7), ("spine", 0.6), ("neck", 0.6), ("Head", 0.6), ("pelvis", 0.6))
LOOK_AROUND_CYCLES = 4
LOOK_YAW = math.radians(55.0)

OUTFIT_GREEN = (70.0, 175.0)    # hue range (degrees) of the outfits' green cloth
HAIR_COLOR = (0.16, 0.11, 0.075)

# Output file -> its parts. "outfits": (pack file, parts left out); "hair": hair styles; "green": what the outfit's
# green becomes (hue in degrees or None for grey, saturation and value factors); "variants": the file's material
# variants, name -> the colours that differ from the default look; "rest": saturation and value factors for the
# ranger texture's other colours (leather, buckles); "hood": the hood's own copy of that texture, its green made this
# colour; "cloak": a cloak modelled here (add_cloak: the hem's height, its colour in sRGB);
#   "green": the ranger outfit's green, as above (the watch's livery: another house, another town);
#   "shirt": the peasant's undyed linen shirt dyed (hue in degrees, saturation, value factor);
#   "hair": the hair's tint (RGB factors on the pack's white hair).
# The default look stays the materials' own: the slate-blue livery, the undyed shirt, dark brown hair.
CHARACTERS = {
    # The thief in dark, earthy colours (the owner, 2026-12-03: less visible in the shadows): umber cloth, the leather
    # and buckles dulled, a black hood and a black cloak. The cloak's colour is black wool's real albedo (about 0.03
    # linear, 0.2 sRGB): guards weigh the thief by what is drawn, and darker than that is darker than coal.
    "Thief.glb": {"outfits": [("Male_Ranger", ["Acc_Pauldron"])], "hair": [],
                  "green": (28.0, 0.32, 0.5), "rest": (0.7, 0.5), "hood": (None, 0.0, 0.2),
                  "cloak": {"hem": 0.42, "colour": (0.21, 0.195, 0.18)}},
    "Male.glb": {"outfits": [("Male_Ranger", []), ("Male_Peasant", [])],
                 "hair": ["Hair_SimpleParted", "Hair_Buzzed", "Hair_Beard"],
                 "green": (212.0, 0.55, 0.8),
                 "variants": {
                     "Red": {"green": (354.0, 0.62, 0.72), "shirt": (8.0, 0.38, 0.85), "hair": (0.05, 0.04, 0.035)},
                     "Green": {"green": (105.0, 0.5, 0.62), "shirt": (85.0, 0.3, 0.85), "hair": (0.42, 0.19, 0.07)},
                     "Grey": {"green": (None, 0.0, 0.72), "shirt": (215.0, 0.25, 0.8), "hair": (0.38, 0.36, 0.34)},
                 }},
    # The women: the ranger's outfit (its hood, pauldrons) in the livery's colours and the peasant dress, on the female
    # body's head; the same colourings as Male.glb, so a script colours either file alike.
    "Female.glb": {"outfits": [("Female_Ranger", []), ("Female_Peasant", [])], "body": "Superhero_Female_FullBody",
                   "hair": ["Hair_Long", "Hair_Buns", "Hair_BuzzedFemale"],
                   "green": (212.0, 0.55, 0.8),
                   "variants": {
                       "Red": {"green": (354.0, 0.62, 0.72), "shirt": (8.0, 0.38, 0.85), "hair": (0.05, 0.04, 0.035)},
                       "Green": {"green": (105.0, 0.5, 0.62), "shirt": (85.0, 0.3, 0.85), "hair": (0.42, 0.19, 0.07)},
                       "Grey": {"green": (None, 0.0, 0.72), "shirt": (215.0, 0.25, 0.8), "hair": (0.38, 0.36, 0.34)},
                   }},
}
CLIPS_FROM = "Male.glb"  # the file whose rig measures the clips' ground speeds (Scripts/AI/Clips.lua)
# What each variant colour recolours: the image whose name starts with this (its copy shows the variant).
# The face's shapes, every character file's (shape keys on the head's parts; MeshComponent.Shapes picks weights): wider
# jaw, a strong chin, a big nose, heavy brows, full or hollow cheeks, a wider or narrower head, a longer face.
FACE_SHAPES = ["Jaw_Wide", "Chin_Strong", "Nose_Big", "Brow_Heavy", "Cheeks_Full", "Cheeks_Hollow", "Head_Wide",
               "Head_Narrow", "Face_Long"]
VARIANT_IMAGES = {"green": "T_Ranger_BaseColor", "shirt": "T_Peasant_BaseColor", "hair": "T_Hair_"}  # hair: T_Hair_<n>_BaseColor
VARIANT_SEPARATOR = "~"  # a variant's images and materials: "<name>~<variant>"
BODY = "Superhero_Male_FullBody"  # the head's body unless a file names its own ("body")


# ------------------------------------------------------------------------------------------------ outside Blender

def find_blender(given):
    for candidate in [given, os.environ.get("BLENDER")] + BLENDER_PLACES:
        if candidate and Path(candidate).is_file():
            return candidate
    return shutil.which("blender")


def add_material_variants(glb, variants):
    """A GLB's bytes with material variants added (glTF KHR_materials_variants). `variants`: [(name, {image name:
    (bytes, MIME type)})]. In each variant, every material whose base colour texture shows one of those images gets a
    copy showing the new image instead (other maps shared), and every primitive drawn with such a material maps the
    variant to the copy. Variants are listed in the given order; the file's own materials stay its default look."""
    json_length = struct.unpack_from("<I", glb, 12)[0]
    doc = json.loads(glb[20:20 + json_length])
    at = 20 + json_length
    bin_length = struct.unpack_from("<I", glb, at)[0]
    binary = bytearray(glb[at + 8:at + 8 + bin_length])
    images, textures, materials = doc["images"], doc["textures"], doc["materials"]
    own_materials = len(materials)
    mappings = {}  # own material -> [(variant index, its copy)]
    for index, (variant, replacements) in enumerate(variants):
        new_images, new_textures = {}, {}
        for m in range(own_materials):
            colour = materials[m].get("pbrMetallicRoughness", {}).get("baseColorTexture")
            if colour is None:
                continue
            texture = colour["index"]
            image_name = images[textures[texture]["source"]].get("name")
            if image_name not in replacements:
                continue
            if image_name not in new_images:  # once per image, however many textures show it
                data, mime = replacements[image_name]
                binary.extend(b"\0" * (-len(binary) % 4))
                doc["bufferViews"].append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
                binary.extend(data)
                images.append({"name": image_name + VARIANT_SEPARATOR + variant, "mimeType": mime,
                               "bufferView": len(doc["bufferViews"]) - 1})
                new_images[image_name] = len(images) - 1
            if texture not in new_textures:
                textures.append(dict(textures[texture], source=new_images[image_name]))
                new_textures[texture] = len(textures) - 1
            material = copy.deepcopy(materials[m])
            material["name"] = material.get("name", f"Material{m}") + VARIANT_SEPARATOR + variant
            material["pbrMetallicRoughness"]["baseColorTexture"]["index"] = new_textures[texture]
            materials.append(material)
            mappings.setdefault(m, []).append((index, len(materials) - 1))
    for mesh in doc.get("meshes", []):
        for primitive in mesh["primitives"]:
            swaps = mappings.get(primitive.get("material"))
            if swaps:
                primitive.setdefault("extensions", {})["KHR_materials_variants"] = {
                    "mappings": [{"material": material, "variants": [variant]} for variant, material in swaps]}
    doc.setdefault("extensions", {})["KHR_materials_variants"] = {"variants": [{"name": name} for name, _ in variants]}
    used = doc.setdefault("extensionsUsed", [])
    if "KHR_materials_variants" not in used:
        used.append("KHR_materials_variants")
    binary.extend(b"\0" * (-len(binary) % 4))
    doc["buffers"][0]["byteLength"] = len(binary)
    text = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    total = 12 + 8 + len(text) + 8 + len(binary)
    return (struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(text), 0x4E4F534A) + text
            + struct.pack("<II", len(binary), 0x004E4942) + bytes(binary))


def write_clips_lua(report):
    lines = ["-- Written by Tools/ImportCharacters.py: do not edit. The characters' clips (Models/Characters/*.glb) and",
             "-- each one's ground speed in m/s (how fast the feet move over the ground at playback rate 1; 0: in place).",
             "-- Scripts scale playback by speed / ground_speed (Actor.animate, Player:update_animation).",
             "return {"]
    for name in sorted(report["clips"]):
        clip = report["clips"][name]
        lines.append(f'    {name} = {{ duration = {clip["duration"]:.3f}, ground_speed = {clip["ground_speed"]:.2f} }},')
    lines.append("}")
    CLIPS_LUA.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def main():
    args = sys.argv[1:]
    blender = None
    if "--blender" in args:
        at = args.index("--blender")
        blender = args[at + 1] if at + 1 < len(args) else None
        del args[at:at + 2]
    if len(args) != 1 or not Path(args[0]).is_dir():
        print(__doc__)
        return 2
    blender = find_blender(blender)
    if not blender:
        print("Blender not found: pass --blender <path> or set BLENDER")
        return 1
    report_path = OUTPUT / "Characters.json"
    command = [blender, "-b", "--factory-startup", "--python", str(Path(__file__).resolve()), "--",
               str(Path(args[0]).resolve()), str(report_path)]
    result = subprocess.run(command)
    if result.returncode != 0 or not report_path.is_file():
        print("Blender failed")
        return 1
    report = json.loads(report_path.read_text(encoding="utf-8"))
    write_clips_lua(report)
    for name, info in report["files"].items():
        print(f"{name}: {info['triangles']} triangles, {info['bytes'] / 1e6:.1f} MB, nodes {', '.join(info['nodes'])}, "
              f"variants {', '.join(info.get('variants', [])) or 'none'}")
    print(f"{len(report['clips'])} clips; {CLIPS_LUA.relative_to(ROOT)} written")
    return 0


# ------------------------------------------------------------------------------------------------ inside Blender

def in_blender(packs, report_path):
    import bpy
    import numpy as np
    from mathutils import Matrix, Quaternion, Vector

    def find(name):
        hits = sorted(Path(packs).rglob(name))
        # The Godot/Unreal glTF exports carry the UE rig the clips are for.
        hits = [h for h in hits if "Unity" not in str(h) and "Blender" not in str(h)] or hits
        if not hits:
            raise SystemExit(f"{name} not found under {packs}")
        return str(hits[0])

    def imported(path):
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=path)
        return [o for o in bpy.data.objects if o not in before]

    def remove(objects):
        for o in list(objects):
            bpy.data.objects.remove(o, do_unlink=True)

    def attach(obj, rig):
        """Onto the rig, skinned: a part parented to a bone (hair "rigged to the head bone") gets that bone's weight on
        every vertex, so it follows the skeleton in the engine, which skins meshes rather than parenting them to joints."""
        world = obj.matrix_world.copy()
        bone = obj.parent_bone if obj.parent_type == 'BONE' else None
        obj.parent = rig
        obj.parent_type = 'OBJECT'
        obj.matrix_world = world
        if not any(m.type == 'ARMATURE' for m in obj.modifiers):
            group = obj.vertex_groups.get(bone or "Head") or obj.vertex_groups.new(name=bone or "Head")
            group.add(list(range(len(obj.data.vertices))), 1.0, 'REPLACE')
            obj.modifiers.new("Armature", 'ARMATURE')
        for m in obj.modifiers:
            if m.type == 'ARMATURE':
                m.object = rig

    def head_only(mesh):
        import bmesh
        keep = {mesh.vertex_groups[n].index for n in ("Head", "neck_01") if n in mesh.vertex_groups}
        drop = [v.index for v in mesh.data.vertices if sum(g.weight for g in v.groups if g.group in keep) < 0.5]
        bm = bmesh.new()
        bm.from_mesh(mesh.data)
        bm.verts.ensure_lookup_table()
        bmesh.ops.delete(bm, geom=[bm.verts[i] for i in drop], context='VERTS')
        bm.to_mesh(mesh.data)
        bm.free()

    def frames(action):
        start, end = action.frame_range
        return int(round(start)), int(round(end))

    def use_action(rig, action):
        rig.animation_data.action = action
        if action and action.slots:
            rig.animation_data.action_slot = action.slots[0]

    # -------------------------------------------------------------- images

    def pixels(image):
        return np.array(image.pixels[:], dtype=np.float32).reshape(-1, 4)

    def hsv(rgb):
        high, low = rgb.max(axis=1), rgb.min(axis=1)
        delta = high - low
        safe = np.maximum(delta, 1e-6)
        r, g, b = rgb[:, 0], rgb[:, 1], rgb[:, 2]
        h = np.where(high == r, ((g - b) / safe) % 6, np.where(high == g, (b - r) / safe + 2, (r - g) / safe + 4)) * 60.0
        s = np.where(high > 0, delta / np.maximum(high, 1e-6), 0)
        return h, s, high

    def recolor(image, inside, hue, new_s, new_v):
        """Blends the pixels toward (hue, new_s, new_v) by `inside` (0-1 per pixel)."""
        rgba = pixels(image)
        rgb = rgba[:, :3]
        new_h = np.full_like(new_v, hue if hue is not None else 0.0)
        c = new_v * new_s
        x = c * (1 - np.abs((new_h / 60.0) % 2 - 1))
        m = new_v - c
        sector = (new_h // 60).astype(int) % 6
        table = np.stack([np.stack([c, x, np.zeros_like(c)], 1), np.stack([x, c, np.zeros_like(c)], 1),
                          np.stack([np.zeros_like(c), c, x], 1), np.stack([np.zeros_like(c), x, c], 1),
                          np.stack([x, np.zeros_like(c), c], 1), np.stack([c, np.zeros_like(c), x], 1)], 0)
        recolored = table[sector, np.arange(sector.size)] + m[:, None]
        rgba[:, :3] = rgb * (1 - inside[:, None]) + recolored * inside[:, None]
        image.pixels[:] = rgba.ravel()

    def green_mask(rgb):
        """The green cloth, softly: full inside the hue range, fading over 15 degrees and at low saturation."""
        h, s, v = hsv(rgb)
        lo, hi = OUTFIT_GREEN
        return np.clip(np.minimum(h - lo, hi - h) / 15.0 + 0.5, 0, 1) * np.clip((s - 0.08) / 0.12, 0, 1)

    def recolor_green(image, target):
        hue, saturation, value = target
        rgb = pixels(image)[:, :3]
        h, s, v = hsv(rgb)
        recolor(image, green_mask(rgb), hue, s * saturation, v * value)

    def dye_shirt(image, target):
        """The peasant's linen shirt (the texture's only pale, unsaturated cloth; the rest is brown wool and leather)."""
        hue, saturation, value = target
        h, s, v = hsv(pixels(image)[:, :3])
        inside = np.clip((0.3 - s) / 0.08, 0, 1) * np.clip((v - 0.45) / 0.08, 0, 1)
        recolor(image, inside, hue, np.full_like(s, saturation), v * value)

    def dull_rest(image, factors):
        """Everything but the green cloth (leather, buckles, stitching) less saturated and darker."""
        saturation, value = factors
        rgba = pixels(image)
        rgb = rgba[:, :3]
        keep = green_mask(rgb)[:, None]
        grey = rgb.max(axis=1, keepdims=True)
        dulled = (grey + (rgb - grey) * saturation) * value
        rgba[:, :3] = rgb * keep + dulled * (1 - keep)
        image.pixels[:] = rgba.ravel()

    def hood_image(image, target):
        """The hood's own copy of the outfit texture, its green cloth in the hood's colour."""
        hood = bpy.data.objects.get("Ranger_Head_Hood")
        if hood is None:
            return
        copy = image.copy()
        copy.name = "T_Hood_BaseColor"
        recolor_green(copy, target)
        for slot in hood.material_slots:
            material = slot.material.copy()
            material.name = slot.material.name + "_Hood"
            for node in material.node_tree.nodes:
                if node.type == 'TEX_IMAGE' and node.image == image:
                    node.image = copy
            slot.material = material

    def tint(image, color):
        rgba = pixels(image)
        rgba[:, :3] *= np.array(color, dtype=np.float32)
        image.pixels[:] = rgba.ravel()

    def finish_images(tmp):
        """Scaled down and saved as JPEG (PNG where alpha matters), so the exporter stores them that way."""
        for image in list(bpy.data.images):
            if image.size[0] == 0:
                continue
            if image.packed_file:
                image.unpack(method='USE_ORIGINAL')  # the pack's file next to the glTF: nothing is written there
            name = image.name.rsplit(".", 1)[0] if image.name.lower().endswith(".png") else image.name
            small = 1024 if image.size[0] >= 4096 else 512 if image.size[0] >= 2048 else image.size[0]
            if image.size[0] != small:
                image.scale(small, small)
            alpha = name.startswith("T_Hair")
            path = Path(tmp) / (name + (".png" if alpha else ".jpg"))
            image.filepath_raw = str(path)
            image.file_format = 'PNG' if alpha else 'JPEG'
            image.save(quality=88)
            image.name = name

    # -------------------------------------------------------------- faces

    # The face's shapes (shape keys, glTF morph targets; MeshComponent.Shapes in the engine): smooth offset fields around
    # landmarks found on the head, applied alike to everything on it (face, eyes, brows, hair, beard, hood), so a beard
    # follows a wider jaw. Weights combine into many faces.
    def smooth(x):
        x = np.clip(x, 0.0, 1.0)
        return x * x * (3 - 2 * x)

    def landmarks(head_points, eyes_centre_z):
        """From the head's vertices (world, Z up, -Y forward): the centre line's nose tip, the chin, the eyes, the top."""
        centre = head_points[np.abs(head_points[:, 0]) < 0.012]
        nose = centre[np.argmin(centre[:, 1])]
        forward = centre[centre[:, 1] < nose[1] + 0.045]
        chin_z = forward[:, 2].min()
        return {"nose": nose, "chin_z": chin_z, "eye_z": eyes_centre_z, "mouth_z": chin_z + (nose[2] - chin_z) * 0.45,
                "top_z": head_points[:, 2].max(), "half_width": np.abs(head_points[:, 0]).max(),
                "front_y": nose[1], "back_y": head_points[:, 1].max()}

    def blob(p, centre, radii):
        d = (p - np.asarray(centre)) / np.asarray(radii)
        return smooth(1.0 - np.sqrt((d * d).sum(1)))

    def face_offsets(p, L):
        """name -> offsets (N, 3) in world metres for points p (N, 3)."""
        x, y, z = p[:, 0], p[:, 1], p[:, 2]
        nose, chin, eye, mouth, top = L["nose"], L["chin_z"], L["eye_z"], L["mouth_z"], L["top_z"]
        hw = L["half_width"]
        # The head and nothing below the neck: full above the chin, gone 5 cm under it.
        # Nothing wider than the head: a pauldron or a collar on the shoulders stays put.
        within = smooth((hw * 1.5 - np.abs(x)) / (hw * 0.5))
        head = smooth((z - (chin - 0.05)) / 0.04) * within
        lower = smooth((eye - 0.01 - z) / (eye - 0.01 - mouth)) * head      # the lower face, fading in below the eyes
        front = smooth((nose[1] + 0.16 - y) / 0.12)                         # the front of the head
        zero = np.zeros_like(x)
        out = {}
        out["Jaw_Wide"] = np.stack([x * 0.16 * lower, zero, zero], 1)
        # Wide and soft, so a beard over the chin moves as the skin under it does; the lips stay.
        # (Its weight ignores depth: whatever lies in front of the chin, skin or beard, moves the same.)
        # Everything under the lips and in front of the neck: the chin and a beard's tip alike, the throat not.
        chin_front = smooth((nose[1] + 0.065 - y) / 0.02)
        chin_w = smooth(1.0 - np.abs(x) / 0.06) * smooth((mouth - 0.004 - z) / 0.012) * chin_front * head
        out["Chin_Strong"] = np.stack([zero, -0.012 * chin_w, -0.008 * chin_w], 1)
        nb = blob(p, (0, nose[1] + 0.012, nose[2] + 0.004), (0.022, 0.03, 0.03))
        base = np.array([0, nose[1] + 0.03, nose[2] + 0.006])
        out["Nose_Big"] = (p - base) * 0.75 * nb[:, None]
        brow = blob(p, (0, nose[1] + 0.025, eye + 0.02), (0.065, 0.045, 0.016))
        out["Brow_Heavy"] = np.stack([zero, -0.012 * brow, -0.003 * brow], 1)
        cheek = blob(np.stack([np.abs(x), zero, z], 1), (hw * 0.62, 0, (eye + mouth) / 2 - 0.004), (0.035, 1.0, 0.03)) * front
        side = np.sign(x)
        out["Cheeks_Full"] = np.stack([side * 0.014 * cheek, -0.006 * cheek, zero], 1)
        hollow = blob(np.stack([np.abs(x), zero, z], 1), (hw * 0.7, 0, mouth + 0.006), (0.03, 1.0, 0.025)) * front
        out["Cheeks_Hollow"] = np.stack([-side * 0.012 * hollow, 0.004 * hollow, zero], 1)
        out["Head_Wide"] = np.stack([x * 0.08 * head, zero, zero], 1)
        out["Head_Narrow"] = -out["Head_Wide"]
        below = np.clip(eye - z, 0, None)
        out["Face_Long"] = np.stack([zero, zero, -below * 0.12 * head * front], 1)
        return out

    def add_face_shapes(meshes):
        """Shape keys FACE_SHAPES on every mesh the fields move (the head's parts), from the Face's landmarks."""
        def world_points(o):
            return np.array([o.matrix_world @ v.co for v in o.data.vertices], dtype=np.float64)
        face = next(o for o in meshes if o.name == "Face")
        eyes = next(o for o in meshes if o.name == "Eyes")
        marks = landmarks(world_points(face), world_points(eyes)[:, 2].mean())
        for o in meshes:
            offsets = face_offsets(world_points(o), marks)
            moved = {name: d for name, d in offsets.items() if np.abs(d).max() > 1e-4}
            if not moved:
                continue
            if not o.data.shape_keys:
                o.shape_key_add(name="Basis")
            inverse = o.matrix_world.to_3x3().inverted()
            for name in FACE_SHAPES:
                if name not in moved:
                    continue
                key = o.shape_key_add(name=name)
                d = moved[name]
                for i, v in enumerate(o.data.vertices):
                    key.data[i].co = v.co + inverse @ Vector(d[i])

    # -------------------------------------------------------------- clips

    def load_library():
        for name in ("UAL1_Standard.glb", "UAL2_Standard.glb"):
            remove(imported(find(name)))
        wanted = set(CLIPS.values())
        for action in list(bpy.data.actions):
            if action.name not in wanted:
                bpy.data.actions.remove(action)
        for game, source in CLIPS.items():
            action = bpy.data.actions.get(source)
            if action is None:
                raise SystemExit(f"the library has no clip {source}")
            action.name = game
            action.use_fake_user = True

    def sample(rig, action, frame):
        use_action(rig, action)
        bpy.context.scene.frame_set(frame)
        return {b.name: (b.location.copy(), b.rotation_quaternion.copy()) for b in rig.pose.bones}

    def bake(rig, name, keys):
        """A new clip from {frame: {bone: (location, rotation)}}."""
        action = bpy.data.actions.new(name)
        action.use_fake_user = True
        use_action(rig, action)
        for frame, pose in keys.items():
            for bone in rig.pose.bones:
                location, rotation = pose[bone.name]
                bone.location = location
                bone.rotation_quaternion = rotation
                bone.keyframe_insert("location", frame=frame)
                bone.keyframe_insert("rotation_quaternion", frame=frame)
        return action

    def shorter_stride(rig, source, name, factors):
        """A new clip from a looping one with each bone's swing about its mean pose scaled down (rotation and, for the
        pelvis, the bob): the same rhythm, a smaller stride and arm swing."""
        start, end = frames(source)
        poses = [sample(rig, source, frame) for frame in range(start, end + 1)]
        keys = {}
        means = {}
        for bone in rig.pose.bones:
            first = poses[0][bone.name][1]
            total = Quaternion((0, 0, 0, 0))
            location = Vector((0, 0, 0))
            for pose in poses:
                rotation = pose[bone.name][1]
                total += rotation if rotation.dot(first) >= 0 else -rotation
                location += pose[bone.name][0]
            means[bone.name] = (location / len(poses), total.normalized())
        for index, pose in enumerate(poses):
            scaled = {}
            for bone, (location, rotation) in pose.items():
                factor = next((f for prefix, f in factors if bone.startswith(prefix)), 1.0)
                mean_location, mean_rotation = means[bone]
                scaled[bone] = (mean_location + (location - mean_location) * factor, mean_rotation.slerp(rotation, factor))
            keys[index] = scaled
        bake(rig, name, keys)

    def author_clips(rig):
        idle = bpy.data.actions["Idle"]
        start, end = frames(idle)
        length = end - start
        total = length * LOOK_AROUND_CYCLES
        # The bones' axes for "turn about the world's up" (in their rest frames).
        up = {name: (rig.data.bones[name].matrix_local.to_3x3().inverted() @ Vector((0, 0, 1))).normalized()
              for name in ("spine_03", "neck_01", "Head")}
        share = {"spine_03": 0.35, "neck_01": 0.25, "Head": 0.4}
        keys = {}
        for frame in range(total + 1):
            pose = sample(rig, idle, start + frame % length if frame < total else start)
            # Look left, back, right, back: a slow sweep with holds at the ends.
            phase = frame / total * 2 * math.pi
            yaw = LOOK_YAW * math.sin(phase) * min(1.0, abs(math.sin(phase)) * 1.6)
            for bone, factor in share.items():
                location, rotation = pose[bone]
                pose[bone] = (location, Quaternion(up[bone], yaw * factor) @ rotation)
            keys[frame] = pose
        bake(rig, "Look_Around", keys)
        shorter_stride(rig, bpy.data.actions["Jog"], "Run", RUN_STRIDE)
        death = bpy.data.actions["Death"]
        last = sample(rig, death, frames(death)[1])
        bake(rig, "Death_Pose", {0: last, 1: last})
        use_action(rig, None)

    def measure(rig, action):
        """Seconds, and the speed of the planted foot over the ground (m/s at rate 1)."""
        start, end = frames(action)
        fps = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base
        feet = []
        use_action(rig, action)
        for frame in range(start, end + 1):
            bpy.context.scene.frame_set(frame)
            feet.append([rig.matrix_world @ rig.pose.bones[f].head for f in ("foot_l", "foot_r")])
        speeds = []
        for i in range(1, len(feet)):
            low = min(feet[i][0].z, feet[i][1].z)
            for k in (0, 1):
                if feet[i][k].z <= low + 0.02:
                    speeds.append((feet[i][k] - feet[i - 1][k]).xy.length * fps)
        speeds.sort()
        ground = speeds[len(speeds) // 2] if speeds else 0.0
        return (end - start) / fps, ground if ground > 0.1 else 0.0

    # -------------------------------------------------------------- one file

    # -------------------------------------------------------------- the cloak

    # A cloak over the back and sides, open at the front, from the neck to below the knees. It is shaped around the
    # figure in its idle (where the arms hang), hangs straight below its widest and flares a little toward the hem, is
    # skinned to the spine, clavicles, pelvis and thighs (the hem follows the thighs halfway, so it swings with the
    # stride), and is then moved back to the rest pose by inverting that skinning. No cloth simulation: it moves with
    # the body and does not flutter.
    CLOAK_AROUND = ("Ranger_Body", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Legs", "Ranger_Body_Belt_1",
                    "Ranger_Body_Belt_2")

    def cloak_weights(p):
        """Bone weights of a point on the cloak, from where it hangs in the idle (the figure facing -Y)."""
        x, z = p.x, p.z
        levels = [(1.42, "spine_03"), (1.30, "spine_03"), (1.18, "spine_02"), (1.07, "spine_01"), (0.97, "pelvis")]
        w = {}
        if z >= levels[0][0]:
            w["spine_03"] = 1.0
        elif z <= levels[-1][0]:
            w["pelvis"] = 1.0
        else:
            for (z0, b0), (z1, b1) in zip(levels, levels[1:]):
                if z1 <= z <= z0:
                    t = (z0 - z) / (z0 - z1)
                    w[b0] = w.get(b0, 0.0) + 1 - t
                    w[b1] = w.get(b1, 0.0) + t
                    break
        # The shoulders carry the top over the clavicles.
        side = float(smooth((abs(x) - 0.07) / 0.12) * smooth((z - 1.32) / 0.12)) * 0.6
        if side > 0:
            w = {b: v * (1 - side) for b, v in w.items()}
            w["clavicle_l" if x > 0 else "clavicle_r"] = side
        # Below the hips the hem follows the thighs halfway (the back's centre their average).
        legs = float(smooth((0.95 - z) / 0.45)) * 0.5
        if legs > 0:
            w = {b: v * (1 - legs) for b, v in w.items()}
            left = 0.5 + 0.5 * max(-1.0, min(1.0, x / 0.14))
            w["thigh_l"] = legs * left
            w["thigh_r"] = legs * (1 - left)
        total = sum(w.values())
        return {b: v / total for b, v in w.items()}

    def add_cloak(rig, spec, tmp, rings=44, columns=48, margin=0.025, flare=0.05, thickness=0.012):
        import bmesh
        scene = bpy.context.scene
        idle = bpy.data.actions["Idle"]
        use_action(rig, idle)
        scene.frame_set(frames(idle)[0])
        depsgraph = bpy.context.evaluated_depsgraph_get()
        points = []
        for name in CLOAK_AROUND:
            o = bpy.data.objects.get(name)
            if o is None:
                continue
            evaluated = o.evaluated_get(depsgraph)
            mesh = evaluated.to_mesh()
            points += [tuple(evaluated.matrix_world @ v.co) for v in mesh.vertices]
            evaluated.to_mesh_clear()
        P = np.array(points)
        cy = float(np.median(P[(P[:, 2] > 1.0) & (P[:, 2] < 1.45), 1]))
        top = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        hem = spec["hem"]
        zs = np.linspace(top, hem, rings)
        # Angles from the back (+Y) about the body's vertical axis: 125 degrees each way at the collar, 100 at the hem.
        ang = np.degrees(np.arctan2(P[:, 0], P[:, 1] - cy))
        rad = np.hypot(P[:, 0], P[:, 1] - cy)
        u = np.linspace(-1, 1, columns)
        radii = np.zeros((rings, columns))
        thetas = np.zeros((rings, columns))
        for i, z in enumerate(zs):
            thetas[i] = u * (125.0 - 25.0 * smooth((top - z) / (top - hem) * 2.5))
            band = np.abs(P[:, 2] - z) < 0.035
            for j, th in enumerate(thetas[i]):
                near = band & (np.abs((ang - th + 180) % 360 - 180) < 9)
                radii[i, j] = rad[near].max() if near.any() else 0.0
        for i in range(1, rings):  # hanging: it does not tuck in below its widest
            radii[i] = np.maximum(radii[i], radii[i - 1])
        for _ in range(4):
            radii[:, 1:-1] = (radii[:, :-2] + 2 * radii[:, 1:-1] + radii[:, 2:]) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
        radii += margin + flare * np.maximum((top - zs)[:, None] - 0.15, 0)

        # A thin shell, so both sides show (the engine culls back faces): the outer sheet, the inner one a little
        # closer to the body's axis, and the edges between them, built in a fixed order so the file is the same on
        # every run.
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")

        def sheet(inset):
            return [[bm.verts.new(((radii[i, j] - inset) * math.sin(math.radians(thetas[i, j])),
                                   cy + (radii[i, j] - inset) * math.cos(math.radians(thetas[i, j])), z))
                     for j in range(columns)] for i, z in enumerate(zs)]

        outer, inner = sheet(0.0), sheet(thickness)

        def quad(corners, cells, smooth_shaded=False):
            face = bm.faces.new(corners)
            face.smooth = smooth_shaded  # the sheets smooth, the 12 mm edges sharp
            for loop, (a, b) in zip(face.loops, cells):
                loop[uv].uv = (a / (columns - 1) * 2.0, 1.0 - b / (rings - 1) * 2.0)

        for i in range(rings - 1):
            for j in range(columns - 1):
                cells = ((j, i), (j, i + 1), (j + 1, i + 1), (j + 1, i))
                quad([outer[b][a] for a, b in cells], cells, True)
                quad([inner[b][a] for a, b in reversed(cells)], tuple(reversed(cells)), True)
        for i in range(rings - 1):  # the front edges
            quad((outer[i][0], inner[i][0], inner[i + 1][0], outer[i + 1][0]), ((0, i), (0, i), (0, i + 1), (0, i + 1)))
            last = columns - 1
            quad((outer[i + 1][last], inner[i + 1][last], inner[i][last], outer[i][last]),
                 ((last, i + 1), (last, i + 1), (last, i), (last, i)))
        for j in range(columns - 1):  # the collar and the hem
            quad((outer[0][j + 1], inner[0][j + 1], inner[0][j], outer[0][j]), ((j + 1, 0), (j + 1, 0), (j, 0), (j, 0)))
            low = rings - 1
            quad((outer[low][j], inner[low][j], inner[low][j + 1], outer[low][j + 1]),
                 ((j, low), (j, low), (j + 1, low), (j + 1, low)))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)  # a closed shell: every face outward
        bmesh.ops.triangulate(bm, faces=bm.faces[:], quad_method='FIXED')
        mesh = bpy.data.meshes.new("Cloak")
        bm.to_mesh(mesh)
        bm.free()
        cloak = bpy.data.objects.new("Cloak", mesh)
        scene.collection.objects.link(cloak)

        # Skinned where it hangs in the idle, then moved back to the rest pose: rest = (sum of w * deform)^-1 @ posed.
        world = rig.matrix_world
        deform = {b.name: world @ rig.pose.bones[b.name].matrix @ b.matrix_local.inverted() @ world.inverted()
                  for b in rig.data.bones}
        groups = {}
        for v in mesh.vertices:
            weights = cloak_weights(v.co)
            blend = Matrix(((0.0,) * 4,) * 4)
            for bone, weight in weights.items():
                blend = blend + deform[bone] * weight
                if bone not in groups:
                    groups[bone] = cloak.vertex_groups.new(name=bone)
                groups[bone].add([v.index], weight, 'REPLACE')
            v.co = blend.inverted() @ v.co
        use_action(rig, None)
        cloak.parent = rig
        cloak.matrix_parent_inverse = rig.matrix_world.inverted()
        cloak.modifiers.new("Armature", 'ARMATURE').object = rig

        # Dark wool: a faint weave and noise over the colour, so the folds read.
        size = 256
        noise = np.random.default_rng(7).normal(0, 1, (size, size))
        for _ in range(2):
            noise = (noise + np.roll(noise, 1, 0) + np.roll(noise, 1, 1)) / 3
        wave = np.sin(np.arange(size) * math.pi / 2)
        shade = 1.0 + 0.1 * noise / noise.std() + 0.025 * wave[None, :] * wave[:, None]
        rgb = np.clip(np.array(spec["colour"])[None, None, :] * shade[:, :, None], 0, 1)
        image = bpy.data.images.new("T_Cloak_BaseColor", size, size)
        image.pixels[:] = np.concatenate([rgb, np.ones((size, size, 1))], axis=2).astype(np.float32).ravel()
        image.filepath_raw = str(Path(tmp) / "T_Cloak_BaseColor.jpg")
        image.file_format = 'JPEG'
        image.save(quality=88)
        material = bpy.data.materials.new("M_Cloak")
        material.use_nodes = True
        bsdf = material.node_tree.nodes["Principled BSDF"]
        texture = material.node_tree.nodes.new("ShaderNodeTexImage")
        texture.image = image
        material.node_tree.links.new(texture.outputs["Color"], bsdf.inputs["Base Color"])
        bsdf.inputs["Roughness"].default_value = 0.95
        bsdf.inputs["Metallic"].default_value = 0.0
        mesh.materials.append(material)
        return cloak

    def build(name, spec, out_dir, tmp):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        rig = None
        for outfit, leave_out in spec["outfits"]:
            objects = imported(find(outfit + ".gltf"))
            this_rig = next(o for o in objects if o.type == 'ARMATURE')
            if rig is None:
                rig = this_rig
                rig.name = "Armature"
            prefix = outfit.split("_", 1)[1]  # Male_Ranger -> Ranger
            for o in objects:
                if o.type != 'MESH':
                    continue
                part = o.name.split("_", 2)[2] if o.name.count("_") >= 2 else o.name
                if o.name.startswith("Icosphere") or part in leave_out:
                    bpy.data.objects.remove(o, do_unlink=True)
                    continue
                o.name = f"{prefix}_{part}"
                attach(o, rig)
            if this_rig is not rig:
                remove([this_rig])
            remove([o for o in bpy.data.objects if o.name.startswith("Icosphere")])
        body = imported(find(spec.get("body", BODY) + ".gltf"))
        for o in body:
            if o.type != 'MESH' or o.name.startswith("Icosphere"):
                continue
            if o.name.lower().startswith("superhero"):
                head_only(o)
                o.name = "Face"
            attach(o, rig)
        remove([o for o in body if o.type == 'ARMATURE' or o.name.startswith("Icosphere")])
        for style in spec["hair"]:
            hair = imported(find(style + ".gltf"))
            for o in hair:
                if o.type == 'MESH' and not o.name.startswith("Icosphere"):
                    o.name = style
                    attach(o, rig)
            remove([o for o in hair if o.type == 'ARMATURE' or o.name.startswith("Icosphere")])

        # One image per texture (each hair file brings its own copy), loaded so its pixels can change.
        for image in sorted(bpy.data.images, key=lambda i: i.name):
            base = re.sub(r"\.\d{3}$", "", image.name)
            first = bpy.data.images.get(base)
            if first is not None and first is not image:
                image.user_remap(first)
                bpy.data.images.remove(image)
        loaded = []
        for image in bpy.data.images:
            try:
                image.pixels[0]
            except (IndexError, RuntimeError):
                continue
            if image.size[0] > 0:
                loaded.append(image)
        # Variants first, from the pack's own colours: copies the exporter leaves out (no material uses them).
        changes = {"green": recolor_green, "shirt": dye_shirt, "hair": tint}
        variant_images = {}  # variant -> [(the image's exported name, its copy)]
        for variant, colours in spec.get("variants", {}).items():
            for key, target in colours.items():
                # Every image the colour covers (Female.glb's hair styles use two hair textures).
                for image in [i for i in loaded if i.name.startswith(VARIANT_IMAGES[key]) and "BaseColor" in i.name]:
                    stem = image.name[:-4] if image.name.lower().endswith(".png") else image.name
                    duplicate = image.copy()
                    duplicate.name = stem + VARIANT_SEPARATOR + variant
                    changes[key](duplicate, target)
                    variant_images.setdefault(variant, []).append((stem, duplicate))
        for image in loaded:
            if image.name.startswith("T_Ranger_BaseColor") and "rest" in spec:
                dull_rest(image, spec["rest"])
            if image.name.startswith("T_Ranger_BaseColor") and "hood" in spec:
                hood_image(image, spec["hood"])
            if image.name.startswith("T_Ranger_BaseColor") and "green" in spec:
                recolor_green(image, spec["green"])
            elif image.name.startswith("T_Hair") and "BaseColor" in image.name:
                tint(image, HAIR_COLOR)
        finish_images(tmp)

        load_library()
        rig.animation_data_create()
        author_clips(rig)
        if "cloak" in spec:
            add_cloak(rig, spec["cloak"], tmp)
        clips = {}
        for action in sorted(bpy.data.actions, key=lambda a: a.name):
            duration, ground = measure(rig, action)
            ground = ground if action.name in MOVING else 0.0
            clips[action.name] = {"duration": round(duration, 3), "ground_speed": round(ground, 2)}
        use_action(rig, None)
        for action in sorted(bpy.data.actions, key=lambda a: a.name):
            track = rig.animation_data.nla_tracks.new()
            track.name = action.name
            track.strips.new(action.name, int(action.frame_range[0]), action)
            track.mute = True

        meshes = [o for o in bpy.data.objects if o.type == 'MESH']
        add_face_shapes([o for o in meshes if o.name != "Cloak"])
        triangles = sum(len(p.vertices) - 2 for o in meshes for p in o.data.polygons)
        path = Path(out_dir) / name
        bpy.ops.export_scene.gltf(filepath=str(path), export_format='GLB', export_animation_mode='NLA_TRACKS',
                                  export_force_sampling=True, export_frame_step=1, export_optimize_animation_size=True,
                                  export_morph=True, export_morph_normal=False, export_morph_animation=False,
                                  export_image_format='AUTO', export_cameras=False,
                                  export_lights=False, export_extras=False)
        if variant_images:
            mime = {".png": "image/png", ".jpg": "image/jpeg"}
            variants = [(variant, {stem: (Path(image.filepath_raw).read_bytes(), mime[Path(image.filepath_raw).suffix])
                                   for stem, image in images})
                        for variant, images in variant_images.items()]
            path.write_bytes(add_material_variants(path.read_bytes(), variants))
        return clips, {"triangles": triangles, "bytes": path.stat().st_size, "nodes": sorted(o.name for o in meshes),
                       "variants": list(spec.get("variants", {}))}

    import tempfile
    report = {"files": {}, "clips": {}}
    with tempfile.TemporaryDirectory() as tmp:
        for name, spec in CHARACTERS.items():
            clips, info = build(name, spec, Path(report_path).parent, tmp)
            report["files"][name] = info
            if name == CLIPS_FROM:
                report["clips"] = clips
    Path(report_path).write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    try:
        import bpy  # noqa: F401  (inside Blender)
    except ImportError:
        sys.exit(main())
    rest = sys.argv[sys.argv.index("--") + 1:]
    in_blender(rest[0], rest[1])
