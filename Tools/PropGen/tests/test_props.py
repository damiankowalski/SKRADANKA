"""PropGen tests: the mesh kit, the .glb writer and reader, the checks, and the committed props matching their
scripts. Python's standard library only (run by CTest as Tools.PropGen, Tools/PropGen/README.md)."""

import functools
import json
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import generate  # noqa: E402
from families import FAMILIES  # noqa: E402
from propgen import blender, blender_kit, check, glb, shape  # noqa: E402
from propgen.mesh import Prop  # noqa: E402

SETTINGS = generate.config()
ASSETS = generate.REPO / "DemoProject" / "Assets"
SCRATCH = generate.REPO / "build" / "PropGenTests"
BLENDER = blender.find()


def scratch():
    """A temporary folder inside the repository's ignored build/: on the assets' drive, so a .glb can name its
    textures by relative URI (Windows CI keeps the repository on D: and the system's temp folder on C:)."""
    SCRATCH.mkdir(parents=True, exist_ok=True)
    return tempfile.TemporaryDirectory(dir=SCRATCH)


def one_box(size=(1.0, 0.5, 0.4), centre=(0, 0.25, 0), rotate=(0, 0, 0)):
    prop = Prop(SETTINGS["materials"], 1)
    prop.box(centre, size, "wood", rotate=rotate)
    return prop


def winds_with(face):
    """The face's points wind counter-clockwise around its normal."""
    a, b, c = face.points[:3]
    ab, ac = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
    n = (ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0])
    return sum(n[i] * face.normal[i] for i in range(3)) > 0


def facing_out(prop):
    """Every face's points wind counter-clockwise around its normal, and the normal points away from the middle."""
    low, high = prop.bounds(0)
    middle = [(low[i] + high[i]) / 2 for i in range(3)]
    for part in prop.parts:
        for face in part.faces:
            a, b, c = face.points[:3]
            ab, ac = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
            n = (ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0])
            if sum(n[i] * face.normal[i] for i in range(3)) <= 0:
                return False
            centre = [sum(p[i] for p in face.points) / len(face.points) for i in range(3)]
            if sum((centre[i] - middle[i]) * face.normal[i] for i in range(3)) <= 0:
                return False
    return True


class MeshTests(unittest.TestCase):
    def test_a_box_has_six_outward_faces_and_twelve_triangles(self):
        prop = one_box()
        self.assertEqual(prop.triangles(), 12)
        self.assertTrue(facing_out(prop))
        low, high = prop.bounds()
        self.assertEqual([round(v, 6) for v in low], [-0.5, 0.0, -0.2])
        self.assertEqual([round(v, 6) for v in high], [0.5, 0.5, 0.2])

    def test_a_turned_box_still_faces_out(self):
        prop = one_box(rotate=(20, 35, -10))
        self.assertTrue(facing_out(prop))

    def test_uvs_are_in_metres_along_the_grain(self):
        prop = Prop(SETTINGS["materials"], 2)
        part = prop.box((0, 0, 0), (2.0, 0.1, 0.3), "wood", grain="x")
        top = next(f for f in part.faces if f.normal == (0.0, 1.0, 0.0))
        us = [uv[0] for uv in top.uvs]
        vs = [uv[1] for uv in top.uvs]
        self.assertAlmostEqual(max(vs) - min(vs), 2.0)       # V runs along the 2 m grain
        self.assertAlmostEqual(max(us) - min(us), 0.3)

    def test_a_board_shows_one_of_the_textures_boards(self):
        prop = Prop(SETTINGS["materials"], 3)
        part = prop.box((0, 0, 0), (0.9, 0.12, 0.02), "wood", grain="x", board=True)
        front = next(f for f in part.faces if f.normal == (0.0, 0.0, 1.0))
        us = sorted({round(uv[0], 6) for uv in front.uvs})
        boards = SETTINGS["materials"]["wood"]["boards_per_repeat"]
        self.assertAlmostEqual(us[1] - us[0], 1 / boards)
        self.assertAlmostEqual((us[0] * boards) % 1, 0.0, places=5)

    def test_aligned_pieces_continue_each_others_texture(self):
        # Two pieces of one wall side by side: where they meet, both show the same point of the texture.
        prop = Prop(SETTINGS["materials"], 10)
        left = prop.box((-1.0, 2.0, 0), (2.0, 4.0, 0.3), "stone", grain="y", aligned=True)
        right = prop.box((1.0, 2.0, 0), (2.0, 4.0, 0.3), "stone", grain="y", aligned=True)
        def front_uv_at(part, x, y):
            face = next(f for f in part.faces if f.normal == (0.0, 0.0, 1.0))
            return next(uv for p, uv in zip(face.points, face.uvs) if abs(p[0] - x) < 1e-9 and abs(p[1] - y) < 1e-9)
        for y in (0.0, 4.0):
            self.assertEqual([round(c, 6) for c in front_uv_at(left, 0.0, y)], [round(c, 6) for c in front_uv_at(right, 0.0, y)])
        # V runs up the wall (stone kept upright).
        face = next(f for f in left.faces if f.normal == (0.0, 0.0, 1.0))
        vs = [uv[1] for uv in face.uvs]
        self.assertAlmostEqual(max(vs) - min(vs), 4.0 / SETTINGS["materials"]["stone"]["metres_per_repeat"])

    def test_a_lathe_faces_out_with_its_caps(self):
        prop = Prop(SETTINGS["materials"], 4)
        prop.lathe([(0.3, 0.0), (0.35, 0.4), (0.3, 0.8)], 12, "wood", caps=(True, True))
        self.assertTrue(facing_out(prop))
        self.assertEqual(prop.triangles(), 12 * 2 * 2 + 2 * 10)

    def test_a_turned_lathe_lies_along_x_and_still_faces_out(self):
        # A cask on its side: the axis along X through the centre, every face out, the caps facing along the axis.
        prop = Prop(SETTINGS["materials"], 5)
        part = prop.lathe([(0.3, -0.4), (0.35, 0.0), (0.3, 0.4)], 12, "wood", centre=(0, 0.5, 0), caps=(True, True),
                          rotate=(0, 0, 90))
        self.assertTrue(facing_out(prop))
        self.assertTrue(all(winds_with(face) for face in part.faces))
        low, high = prop.bounds()
        self.assertAlmostEqual(low[0], -0.4, places=6)
        self.assertAlmostEqual(high[0], 0.4, places=6)
        self.assertAlmostEqual(low[1], 0.5 - 0.35, places=2)
        caps = [face.normal for face in part.faces[-2:]]
        self.assertEqual(sorted(round(n[0]) for n in caps), [-1, 1])

    def test_an_inside_lathe_faces_the_axis_and_its_floor_faces_up(self):
        prop = Prop(SETTINGS["materials"], 3)
        part = prop.lathe([(0.2, 0.02), (0.25, 0.3)], 12, "wood", caps=(True, False), inside=True)
        for face in part.faces[:-1]:
            middle = [sum(p[i] for p in face.points) / len(face.points) for i in range(3)]
            self.assertLess(face.normal[0] * middle[0] + face.normal[2] * middle[2], 0.0)
        self.assertEqual(part.faces[-1].normal, (0.0, 1.0, 0.0))
        # Winding still agrees with the normal (the checks read it so), here and in the written file.
        self.assertTrue(all(winds_with(face) for face in part.faces))

    def test_a_smooth_lathe_has_unit_vertex_normals_pointing_out(self):
        prop = Prop(SETTINGS["materials"], 4)
        part = prop.lathe([(0.1, 0.0), (0.2, 0.2), (0.1, 0.4)], 16, "clay", smooth=True)
        for face in part.faces:
            self.assertEqual(len(face.vertex_normals), len(face.points))
            for point, normal in zip(face.points, face.vertex_normals):
                self.assertAlmostEqual(sum(n * n for n in normal), 1.0, places=6)
                self.assertGreater(normal[0] * point[0] + normal[2] * point[2], 0.0)
                self.assertGreater(sum(normal[i] * face.normal[i] for i in range(3)), 0.0)
        # The widest ring's normal is horizontal: the round belly has no crease there.
        belly = [n for f in part.faces for p, n in zip(f.points, f.vertex_normals) if abs(p[1] - 0.2) < 1e-9]
        self.assertTrue(all(abs(n[1]) < 1e-9 for n in belly))
        primitive = prop.primitives(0)["clay"]
        self.assertIn(part.faces[0].vertex_normals[0], primitive[1])

    def test_a_prism_faces_out_and_its_front_continues_the_props_coordinates(self):
        prop = Prop(SETTINGS["materials"], 1)
        prop.prism([(-3.0, 0.0), (3.0, 0.0), (0.0, 2.5)], 0.3, "plaster")
        self.assertTrue(facing_out(prop))
        self.assertEqual(prop.triangles(), 1 + 1 + 3 * 2)
        front = next(f for f in prop.parts[0].faces if f.normal == (0.0, 0.0, 1.0))
        per_metre = 1.0 / SETTINGS["materials"]["plaster"]["metres_per_repeat"]
        for point, uv in zip(front.points, front.uvs):
            self.assertAlmostEqual(uv[0], point[0] * per_metre)
            self.assertAlmostEqual(uv[1], point[1] * per_metre)

    def test_blender_uvs_follow_a_vaults_curve_and_a_shafts_turn(self):
        # A vault's face over the crown: U runs on around the curve; a lathe's face across the seam stays whole.
        per_metre = 0.5
        points = [(0.1, 1.5 * math.cos(0.1), 0.0), (-0.1, 1.5 * math.cos(0.1), 0.0), (-0.1, 1.5, 1.0)]
        uvs = blender_kit.uvs_of(points, (0, -1, 0), ("arc", 0, 0, 1.5), per_metre)
        self.assertLess(uvs[0][0], uvs[1][0])
        self.assertAlmostEqual(uvs[2][1], 1.0 * per_metre)
        seam = [(1.0, 0.0, -0.01), (1.0, 1.0, 0.01)]
        uvs = blender_kit.uvs_of(seam, (1, 0, 0), ("lathe", 1.0), 1.0)
        self.assertLess(abs(uvs[0][0] - uvs[1][0]), 0.1)
        # Box: each face along its main axis, in the prop's own metres.
        uvs = blender_kit.uvs_of([(2.0, 1.0, 0.5)], (0.1, 0.2, 0.9), "box", 0.5)
        self.assertEqual(uvs, [(1.0, 0.5)])

    def test_the_same_seed_builds_the_same_prop(self):
        a, b = (generate.build(FAMILIES["barrel"], "wine", SETTINGS)[0] for _ in range(2))
        self.assertEqual(a.primitives(0), b.primitives(0))


class GlbTests(unittest.TestCase):
    def test_a_prop_round_trips(self):
        with scratch() as folder:
            path = Path(folder) / "Models" / "box.glb"
            path.parent.mkdir()
            prop = one_box()
            glb.write(path, "box", prop.primitives(0), SETTINGS["materials"], folder)
            gltf, binary = glb.read(path)
            self.assertEqual(gltf["asset"]["version"], "2.0")
            primitive = gltf["meshes"][0]["primitives"][0]
            positions = glb.read_accessor(gltf, binary, primitive["attributes"]["POSITION"])
            self.assertEqual(len(positions), 24)
            self.assertEqual(len(glb.read_accessor(gltf, binary, primitive["indices"])), 36)
            accessor = gltf["accessors"][primitive["attributes"]["POSITION"]]
            self.assertEqual(accessor["min"], [-0.5, 0.0, -0.20000000298023224])
            # Textures are referenced, not embedded: relative to the .glb, inside the assets.
            self.assertEqual(gltf["images"][0]["uri"], "../" + SETTINGS["materials"]["wood"]["albedo"])
            self.assertEqual(gltf["samplers"][0]["wrapS"], glb.REPEAT)

    def test_writing_twice_gives_the_same_bytes(self):
        with scratch() as folder:
            prop = generate.build(FAMILIES["chair"], "slatted", SETTINGS)[0]
            a = glb.write(Path(folder) / "a.glb", "c", prop.primitives(0), SETTINGS["materials"], folder)
            b = glb.write(Path(folder) / "b.glb", "c", prop.primitives(0), SETTINGS["materials"], folder)
            self.assertEqual(a, b)

    def test_a_shared_mesh_is_the_same_triangles_with_equal_corners_stored_once(self):
        with scratch() as folder:
            prop = one_box()
            read = {}
            for shared in (False, True):
                path = Path(folder) / f"{shared}.glb"
                glb.write(path, "box", prop.primitives(0), SETTINGS["materials"], folder, shared=shared)
                gltf, binary = glb.read(path)
                primitive = gltf["meshes"][0]["primitives"][0]
                corners = list(zip(*(glb.read_accessor(gltf, binary, primitive["attributes"][name])
                                     for name in ("POSITION", "NORMAL", "TEXCOORD_0"))))
                read[shared] = corners, [corners[i] for i in glb.read_accessor(gltf, binary, primitive["indices"])]
            self.assertEqual(read[True][1], read[False][1])
            self.assertEqual(len(read[True][0]), len(set(read[True][1])))

    def test_broken_files_are_rejected(self):
        with scratch() as folder:
            for name, data in (("short.glb", b"glTF"), ("text.glb", b"not a glb at all, just some words here"),
                               ("version.glb", struct.pack("<III", 0x46546C67, 1, 12))):
                path = Path(folder) / name
                path.write_bytes(data)
                with self.assertRaises(ValueError, msg=name):
                    glb.read(path)
                result, problems = check.inspect(path, folder)
                self.assertTrue(problems and "unreadable" in problems[0], name)


class CheckTests(unittest.TestCase):
    def write_prop(self, folder, prop, budget="furniture", stem="thing_one"):
        root = Path(folder) / "thing"
        root.mkdir(parents=True, exist_ok=True)
        files = {}
        for lod in range(3):
            name = f"{stem}.glb" if lod == 0 else f"{stem}_lod{lod}.glb"
            glb.write(root / name, stem, prop.primitives(lod), SETTINGS["materials"], ASSETS)
            files[f"lod{lod}"] = name
        meta = root / f"{stem}.json"
        meta.write_text(json.dumps({"budget": budget, "files": files, "collision": [{"center": [0, 0, 0], "half_extents": [1, 1, 1]}],
                                    "triangles": [prop.triangles(l) for l in range(3)]}), encoding="utf-8")
        return meta

    def test_a_good_prop_passes(self):
        with scratch() as folder:
            prop = Prop(SETTINGS["materials"], 5)
            prop.box((0, 0.5, 0), (1, 1, 1), "wood", lods=(0, 1, 2))
            self.assertEqual(check.check_prop(self.write_prop(folder, prop), SETTINGS, ASSETS), [])

    def test_only_a_floors_relief_may_reach_a_little_below_its_pivot(self):
        for pivot, depth, passes in (("floor", 0.03, True), ("floor", 0.2, False), (None, 0.03, False)):
            with scratch() as folder:
                prop = Prop(SETTINGS["materials"], 0)
                prop.box((0, 0.5 - depth / 2, 0), (1.0, 1.0 + depth, 1.0), "wood")
                meta = self.write_prop(folder, prop)
                provenance = json.loads(meta.read_text(encoding="utf-8"))
                meta.write_text(json.dumps(provenance | ({"pivot": pivot} if pivot else {})), encoding="utf-8")
                problems = check.check_prop(meta, SETTINGS, ASSETS)
                self.assertEqual(not any("not on the pivot" in p for p in problems), passes, f"{pivot} {depth}: {problems}")

    def test_a_walls_facing_has_its_pivot_on_the_walls_face(self):
        for pivot, z, passes in (("face", 0.2, True), (None, 0.2, False), ("face", 0.3, False)):  # a slab 0.5 m deep, its middle at z
            with scratch() as folder:
                prop = Prop(SETTINGS["materials"], 0)
                prop.box((0, 0.5, z), (1.0, 1.0, 0.5), "wood")
                meta = self.write_prop(folder, prop)
                provenance = json.loads(meta.read_text(encoding="utf-8"))
                meta.write_text(json.dumps(provenance | ({"pivot": pivot} if pivot else {})), encoding="utf-8")
                problems = check.check_prop(meta, SETTINGS, ASSETS)
                self.assertEqual(not any("pivot" in p for p in problems), passes, f"{pivot} {z}: {problems}")

    def test_a_floating_prop_off_its_pivot_fails(self):
        with scratch() as folder:
            prop = Prop(SETTINGS["materials"], 6)
            prop.box((0.6, 0.7, 0), (1, 1, 1), "wood")
            problems = check.check_prop(self.write_prop(folder, prop), SETTINGS, ASSETS)
            self.assertTrue(any("not on the pivot" in p for p in problems), problems)
            self.assertTrue(any("off the pivot along x" in p for p in problems), problems)

    def test_inside_out_faces_fail(self):
        with scratch() as folder:
            prop = Prop(SETTINGS["materials"], 7)
            part = prop.box((0, 0.5, 0), (1, 1, 1), "wood")
            for face in part.faces:
                face.points.reverse()
                face.uvs.reverse()
            problems = check.check_prop(self.write_prop(folder, prop), SETTINGS, ASSETS)
            self.assertTrue(any("face away" in p for p in problems), problems)

    def test_over_budget_and_heavy_lods_fail(self):
        with scratch() as folder:
            prop = Prop(SETTINGS["materials"], 8)
            for n in range(50):  # 600 triangles in every LOD
                prop.box((0, 0.5, 0), (1, 1, 1 - n / 100), "wood")
            problems = check.check_prop(self.write_prop(folder, prop, budget="clutter"), SETTINGS, ASSETS)
            self.assertTrue(any("over the clutter budget" in p for p in problems), problems)
            self.assertTrue(any("LOD1 has 600" in p for p in problems), problems)

    def test_a_texture_on_another_drive_is_outside_the_assets(self):
        # Windows: commonpath raises for paths on different drives; that is "outside", not a crash.
        from unittest import mock
        with mock.patch("os.path.commonpath", side_effect=ValueError("paths on different drives")):
            self.assertFalse(check.inside(Path("/elsewhere/oak.png"), ASSETS.resolve()))
        self.assertTrue(check.inside(ASSETS.resolve() / "Textures" / "oak.png", ASSETS.resolve()))

    def test_a_missing_texture_fails(self):
        with scratch() as folder:
            materials = {"ghost": {"albedo": "Textures/Nowhere/none_albedo.png"}}
            prop = Prop(materials, 9)
            prop.box((0, 0.5, 0), (1, 1, 1), "ghost")
            path = Path(folder) / "ghost.glb"
            glb.write(path, "ghost", prop.primitives(0), materials, ASSETS)
            _, problems = check.inspect(path, ASSETS)
            self.assertTrue(any("is missing" in p for p in problems), problems)


class FamilyTests(unittest.TestCase):
    def build(self, family, variant):
        return generate.build(FAMILIES[family], variant, SETTINGS)[0]

    def test_a_stools_legs_stand_out_at_the_foot_or_upright(self):
        for variant in ("milking", "tavern"):
            prop = self.build("stool", variant)
            for leg in (part for part in prop.parts if part.name == "leg"):
                points = [p for face in leg.faces for p in face.points]
                top = [p for p in points if p[1] > max(q[1] for q in points) - 1e-6]
                foot = [p for p in points if p[1] < min(q[1] for q in points) + 0.01]
                radius = lambda group: sum(math.hypot(p[0], p[2]) for p in group) / len(group)
                self.assertGreaterEqual(radius(foot), radius(top) - 1e-6, variant)

    def test_open_vessels_have_an_inside(self):
        for family, variant in (("bucket", "well"), ("bucket", "washtub"), ("pottery", "bowl"), ("pottery", "mug"),
                                ("pottery", "jug"), ("pottery", "storage_jar")):
            prop = self.build(family, variant)
            names = {part.name for part in prop.parts if 0 in part.lods}
            self.assertIn("inside" if family == "pottery" else "inner", names, variant)
            # Nothing closes the top: no upward face spans the whole opening.
            low, high = prop.bounds(0)
            caps = [f for part in prop.parts if 0 in part.lods and part.name not in ("handle", "bail") for f in part.faces
                    if f.normal == (0.0, 1.0, 0.0) and abs(f.points[0][1] - high[1]) < 1e-9 and len(f.points) > 4]
            self.assertEqual(caps, [], variant)


    def test_a_carved_or_free_face_winds_with_its_normal_and_slivers_are_left_out(self):
        prop = Prop(SETTINGS["materials"], 1)
        part = shape.part(prop, "bone", (0,), "test")
        square = [(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)]
        for normal in ((0, 1, 0), (0, -1, 0)):
            shape.face(part, square, normal, [(0, 0)] * 4)
            self.assertEqual(tuple(part.faces[-1].normal), tuple(map(float, normal)))
        shape.face(part, [(0, 0, 0), (1, 0, 0), (2, 0, 0)], (0, 1, 0), [(0, 0)] * 3)
        self.assertEqual(len(part.faces), 2)

    def test_the_catacombs_leave_room_for_a_man(self):
        # The plan is the level's, so a vault that comes down too low would stop the guard on his beat.
        catacomb = FAMILIES["catacomb"]
        for spring, rise in (catacomb.ENTRY, (catacomb.SPRING, catacomb.RISE), catacomb.CRYPT, catacomb.OSSUARY):
            self.assertGreaterEqual(catacomb.arc(0.6, spring, rise), 2.0)
        for place in catacomb.VARIANTS:
            prop = self.build("catacomb", place)
            floor = [p for part in prop.parts if part.name == "floor" and 0 in part.lods for f in part.faces for p in f.points]
            self.assertTrue(floor, place)
            low, high = prop.bounds(0)
            self.assertGreaterEqual(high[1], 2.3, place)
            if place != "tunnel":  # its floor climbs the steps
                self.assertLess(max(p[1] for p in floor), 1e-6, place)

    def test_a_lanterns_pane_glows_brightest_before_its_flame(self):
        # Evenly lit panes were a flat white rectangle in the dark (the tunnel's lantern).
        prop = self.build("lantern", "hand")
        for lod in range(3):
            panes = [face for part in prop.parts if part.name == "pane" and lod in part.lods for face in part.faces]
            self.assertTrue(panes, lod)
            low, high = (pick(p[1] for face in panes for p in face.points) for pick in (min, max))
            for face in panes:
                for point, (_, v) in zip(face.points, face.uvs):  # V runs down wax_glow.png, from white-hot to nothing
                    middle = max(abs(point[0]), abs(point[2])) > 0 and min(abs(point[0]), abs(point[2])) < 1e-6 and low + 0.01 < point[1] < high - 0.01
                    if v < 0.2:
                        self.assertTrue(middle, f"LOD{lod}: the hot spot at a pane's rim")
                    if point[1] < low + 1e-6 or point[1] > high - 1e-6:
                        self.assertGreater(v, 0.6, f"LOD{lod}: a rim as bright as the flame")

    def test_the_manor_is_drawn_to_its_plan(self):
        # The rooms' shells stand on the level's plan: a floor to walk on, a ceiling over a man's head, no window in a
        # doorway, the doorways themselves open.
        manor = FAMILIES["manor"]
        for variant, spec in manor.VARIANTS.items():
            if spec["part"] != "room":
                continue
            prop = self.build("manor", variant)
            low, high = prop.bounds(0)
            self.assertAlmostEqual(low[1], 0.0, delta=0.03, msg=variant)
            self.assertGreaterEqual(high[1], 3.6, variant)
            rects = (manor.UPPER if spec["storey"] else manor.GROUND)[spec["name"]]
            self.assertLessEqual(high[0] - low[0], max(r[2] for r in rects) - min(r[0] for r in rects) + 0.31, variant)  # sills in the doorways
            self.assertLessEqual(high[2] - low[2], max(r[3] for r in rects) - min(r[1] for r in rects) + 0.31, variant)
        for side, storeys in manor.WINDOWS.items():
            axis, line, _ = manor.SIDES[side]
            doors = manor.holes_on(axis, line, manor.GROUND_OPENINGS)
            for along in storeys[0]:
                for centre, width, _ in doors:
                    self.assertGreater(abs(along - centre), (width + manor.WINDOW[0]) / 2, f"{side}: a window in a door")

    def test_the_manors_joinery_keeps_off_its_doors_and_windows(self):
        # The raised panels stand in front of the walls: none may cross a doorway or a window, none may stand out so far
        # that a body, stopped by the wall's plain box, would sink into it.
        manor, oak = FAMILIES["manor"], FAMILIES["manor_oak"]
        w, h, sill = manor.WINDOW
        for name in oak.PANELS:
            prop = self.build("manor_oak", f"{name.lower()}_panels")
            ox, oz = manor.origin(f"room_{name.lower()}")
            base, runs = oak.PANELS[name][0][0], manor.runs(manor.GROUND[name])
            for face in (face for part in prop.parts for face in part.faces):
                x, y, z = (sum(p[i] for p in face.points) / len(face.points) for i in range(3))
                x, y, z = x + ox, y + base, z + oz
                near = []
                for axis, line, facing, a, b in runs:
                    off, along = (x, z) if axis == "x" else (z, x)
                    if -0.001 <= (off - line) * facing - manor.INNER <= 0.036 and a < along < b:
                        near.append((axis, line, along))
                self.assertTrue(near, f"{name}: a panel at {x:.2f}, {y:.2f}, {z:.2f} is on no wall")
                for axis, line, along in near:
                    for centre, width, top in manor.holes_on(axis, line, manor.GROUND_OPENINGS):
                        self.assertFalse(abs(along - centre) < width / 2 and y < top, f"{name}: a panel in a doorway")
                    side = manor.side_of(axis, line)
                    for centre in manor.WINDOWS[side][0] if side else ():
                        self.assertFalse(abs(along - centre) < w / 2 and sill < y < sill + h, f"{name}: a panel in a window")


@functools.cache
def blender_props():
    """Every Blender family, built once for all the tests."""
    return blender.build_families([module for module in FAMILIES.values() if generate.in_blender(module)], SETTINGS["materials"], BLENDER)


@unittest.skipUnless(BLENDER, "Blender is not installed: the Blender families' committed files are checked instead")
class BlenderFamilyTests(unittest.TestCase):
    """The Blender families, built through Blender (on the owner's Mac; CI has no Blender)."""

    @classmethod
    def setUpClass(cls):
        cls.built = blender_props()

    def test_bevelled_blocks_are_heavier_up_close_and_the_same_size(self):
        for name in ("arch", "vault", "column"):
            for variant, prop in self.built[name].items():
                with self.subTest(prop=f"{name}_{variant}"):
                    self.assertGreater(prop.triangles(0), prop.triangles(1))
                    for a, b in zip(prop.bounds(0), prop.bounds(1)):
                        for i in range(3):
                            self.assertAlmostEqual(a[i], b[i], places=3)

    def test_every_face_winds_with_its_normal(self):
        for name, props in self.built.items():
            for variant, prop in props.items():
                for part in prop.parts:
                    for face in part.faces:
                        self.assertTrue(winds_with(face), f"{name}_{variant}: {part.name}")

    def test_the_catacombs_stones_leave_the_ways_open(self):
        # What is solid is the plan's boxes and `catacomb`'s vaults: a stone drawn inside them would be walked through.
        catacomb = FAMILIES["catacomb"]
        for place, spec in catacomb.PLAN.items():
            x0, z0, x1, z1 = spec["rect"]
            ox, oz = catacomb.origin(place)
            for part in self.built["masonry"][place].parts:
                # The arches stand 9 cm proud on their pilasters, the tunnel's rough rock a few; the steps climb.
                keep = {"rib": 0.13, "post": 0.13, "rock": 0.05}.get(part.name, 0.02)  # thinning lifts a face by up to a centimetre
                if part.name in ("floor", "step", "steps"):
                    continue
                for x, y, z in (p for face in part.faces for p in face.points):
                    if 0.05 < y < 1.4:
                        inside = min(x + ox - x0, x1 - x - ox, z + oz - z0, z1 - z - oz) - catacomb.INNER
                        self.assertLess(inside, keep, f"{place}: {part.name} stands in the way")

    def test_the_manors_stones_stay_in_the_wall_and_leave_the_doorways_open(self):
        manor, stone = FAMILIES["manor"], FAMILIES["manor_stone"]
        for variant, prop in self.built["manor_stone"].items():
            spec = stone.VARIANTS[variant]
            axis, line, facing, a, b = stone.run_of(manor, **spec)
            ox, oz = stone.origin(manor, **spec)
            doors = manor.holes_on(axis, line, manor.GROUND_OPENINGS)
            # Thinning the relief out may lift a face by a millimetre or two.
            for face in (face for part in prop.parts for face in part.faces):
                x, y, z = (sum(p[i] for p in face.points) / 3 for i in range(3))
                off, along = (x + ox, z + oz) if axis == "x" else (z + oz, x + ox)
                self.assertLess((off - line) * facing - manor.INNER, 0.005, f"{variant}: a stone stands out of the wall")
                for centre, width, top in doors:
                    self.assertFalse(abs(along - centre) < width / 2 - 0.03 and y < top - 0.03, f"{variant}: a stone in a doorway")

    def test_the_manors_fronts_keep_off_doors_and_windows_and_the_grounds_stones_stay_in_the_walls(self):
        manor, grounds = FAMILIES["manor"], FAMILIES["manor_grounds"]
        w, h, sill = manor.WINDOW
        for side, (axis, line, out) in manor.SIDES.items():
            ox, oz = grounds.origin(manor, side)
            doors = manor.holes_on(axis, line, manor.GROUND_OPENINGS)
            for face in (face for part in self.built["manor_grounds"][f"front_{side}"].parts for face in part.faces):
                x, y, z = (sum(p[i] for p in face.points) / len(face.points) for i in range(3))
                off, along = (x + ox, z + oz) if axis == "x" else (z + oz, x + ox)
                self.assertLess((off - line) * out - manor.INNER, 0.065, f"{side}: a stone stands far out of the wall")
                for centre, width, top in doors:
                    self.assertFalse(abs(along - centre) < width / 2 - 0.03 and y < top - 0.03, f"{side}: a stone in a doorway")
                for centre in manor.WINDOWS[side][0]:
                    self.assertFalse(abs(along - centre) < w / 2 - 0.03 and sill + 0.03 < y < sill + h - 0.03, f"{side}: a stone before a window")
        for variant in ("wall_a", "wall_b", "wall_c"):
            for part in self.built["manor_grounds"][variant].parts:
                for z in (p[2] for face in part.faces for p in face.points if p[1] < 3.9):
                    self.assertGreater(z, -grounds.WALL[1] / 2 - grounds.PROUD - 0.005, f"{variant}: {part.name} reaches into the garden")

    def test_an_arch_leaves_its_opening_free_up_to_the_springing(self):
        for variant, prop in self.built["arch"].items():
            parameters = FAMILIES["arch"].VARIANTS[variant]
            half, low = parameters["span"] / 2 - 0.01, parameters["springing"]
            for centre, extents in prop.collision:
                # No collision box reaches into the doorway below the springing.
                overlaps_x = centre[0] - extents[0] < half and centre[0] + extents[0] > -half
                self.assertFalse(overlaps_x and centre[1] - extents[1] < low - 0.001, f"{variant}: {centre} {extents}")
            for part in prop.parts:
                for face in part.faces:
                    for p in face.points:
                        self.assertFalse(abs(p[0]) < half and p[1] < low - 0.01, f"{variant}: {part.name} at {p}")

    def test_a_vault_sits_on_its_springing_and_its_intrados_faces_the_axis(self):
        for variant, prop in self.built["vault"].items():
            low, high = prop.bounds(0)
            self.assertAlmostEqual(low[1], 0.0, places=4)
            r = FAMILIES["vault"].VARIANTS[variant]["span"] / 2
            for part in prop.parts:
                if part.name != "intrados":
                    continue
                for face in part.faces:
                    centre = [sum(p[i] for p in face.points) / len(face.points) for i in range(3)]
                    self.assertLess(centre[0] * face.normal[0] + centre[1] * face.normal[1], 0, variant)
                    for n in face.vertex_normals:
                        self.assertAlmostEqual(math.sqrt(sum(c * c for c in n)), 1.0, places=4)
            self.assertAlmostEqual(high[1], r + FAMILIES["vault"].SHELL, places=3)


    def test_a_baskets_inside_faces_its_axis_and_its_floor_faces_up(self):
        for variant, prop in self.built["basket"].items():
            for part in prop.parts:
                for face in part.faces:
                    centre = [sum(p[i] for p in face.points) / len(face.points) for i in range(3)]
                    if part.name == "inside":
                        self.assertLess(centre[0] * face.normal[0] + centre[2] * face.normal[2], 0, variant)
                    elif part.name in ("floor", "foot"):
                        self.assertAlmostEqual(face.normal[1], 1.0 if part.name == "floor" else -1.0, places=5)

    def test_a_tablecloth_never_cuts_into_its_table_and_stays_on_the_floor(self):
        for variant, prop in self.built["cloth"].items():
            parameters = FAMILIES["cloth"].VARIANTS[variant]
            if parameters["kind"] != "tablecloth":
                continue
            (length, width), height = parameters["size"], parameters["height"]
            table = FAMILIES["table"].VARIANTS[variant.split("_")[1]]
            self.assertEqual((table["length"], table["width"], table["height"]), (length, width, height), variant)
            for lod in range(3):
                for part in prop.parts:
                    if lod not in part.lods:
                        continue
                    for face in part.faces:
                        for x, y, z in face.points:
                            self.assertGreaterEqual(y, -1e-6, variant)
                            if abs(x) < length / 2 - 1e-3 and abs(z) < width / 2 - 1e-3:
                                self.assertGreater(y, height, f"{variant} LOD{lod} at {(x, y, z)}")

    def test_a_beds_blanket_and_pillows_lie_above_its_mattress(self):
        for variant, prop in self.built["bed"].items():
            parameters = FAMILIES["bed"].VARIANTS[variant]
            top = parameters["rails"] + parameters["mattress"]
            hw, hl = parameters["width"] / 2 - 0.02, parameters["length"] / 2 - 0.055  # bed.py: the mattress
            for part in prop.parts:
                if part.name not in ("blanket", "pillow", "turndown"):
                    continue
                for face in part.faces:
                    for x, y, z in face.points:
                        # Over the mattress's flat top (away from where it rounds) nothing sinks below it.
                        if abs(x) < hw - 0.06 and abs(z) < hl - 0.06:
                            self.assertGreater(y, top - 0.025, f"{variant}: {part.name} at {(x, y, z)}")


class CommittedPropsTests(unittest.TestCase):
    def test_every_committed_prop_passes_the_checks(self):
        self.assertEqual(check.check_folder(generate.REPO / SETTINGS["output"], SETTINGS, ASSETS), [])

    def test_the_committed_props_are_what_the_scripts_make(self):
        # Like the demo's scenes: the scripts are the source, the files must be regenerated after a change.
        # Blender families only where the Blender that made them is (the owner's Mac): elsewhere their sources' hash is
        # checked below.
        out = generate.REPO / SETTINGS["output"]
        same_blender = BLENDER and blender.version(BLENDER) == json.loads(
            (out / "arch" / "arch_round.json").read_text(encoding="utf-8"))["blender"]
        names = [name for name, module in FAMILIES.items() if same_blender or not generate.in_blender(module)]
        with scratch() as folder:
            fresh = Path(folder) / "Assets" / "Models" / "Props"
            generate.generate(names, SETTINGS, ASSETS, fresh, BLENDER if same_blender else None, blender_props() if same_blender else None)
            for path in sorted(fresh.rglob("*")):
                if path.is_dir():
                    continue
                committed = out / path.relative_to(fresh)
                self.assertTrue(committed.is_file(), f"{committed} is missing: run Tools/PropGen/generate.py")
                if path.suffix == ".glb":
                    # Image URIs differ (relative to another folder); everything else must be the same.
                    a, _ = glb.read(path)
                    b, _ = glb.read(committed)
                    for gltf in (a, b):
                        gltf.pop("images", None)
                    self.assertEqual(a, b, f"{committed.name} is stale: run Tools/PropGen/generate.py")
                else:
                    self.assertEqual(json.loads(path.read_text()), json.loads(committed.read_text()),
                                     f"{committed.name} is stale: run Tools/PropGen/generate.py")

    def test_a_blender_familys_files_were_made_from_its_current_script(self):
        # Without Blender a Blender family cannot be rebuilt here; its provenance must name today's sources.
        out = generate.REPO / SETTINGS["output"]
        for name, module in FAMILIES.items():
            if not generate.in_blender(module):
                continue
            expected = generate.source_hash(*generate.sources(module))
            for variant in module.VARIANTS:
                provenance = json.loads((out / name / f"{name}_{variant}.json").read_text(encoding="utf-8"))
                self.assertEqual(provenance["source_hash"], expected,
                                 f"{name}_{variant} is stale: run Tools/PropGen/generate.py {name} (needs Blender)")
                self.assertTrue(provenance["blender"].startswith("Blender 4.5"), provenance["blender"])

    def test_every_family_is_well_formed(self):
        for name, module in FAMILIES.items():
            self.assertIn(getattr(module, "ENGINE", "kit"), ("kit", "blender"))
            self.assertEqual(name, module.FAMILY)
            self.assertIn(module.BUDGET, SETTINGS["budgets"])
            self.assertTrue(module.VARIANTS, name)
            for variant in module.VARIANTS:
                self.assertRegex(variant, r"^[a-z][a-z0-9_]*$")


if __name__ == "__main__":
    unittest.main()
