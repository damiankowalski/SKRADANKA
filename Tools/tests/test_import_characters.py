"""Tools/ImportCharacters.py outside Blender: the material variants it adds to an exported GLB; the hats' table."""

import json
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import ImportCharacters  # noqa: E402


def make_glb(doc, binary):
    text = json.dumps(doc).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary += b"\0" * (-len(binary) % 4)
    return (struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(binary)) + struct.pack("<II", len(text), 0x4E4F534A)
            + text + struct.pack("<II", len(binary), 0x004E4942) + binary)


def read_glb(glb):
    magic, version, total = struct.unpack_from("<III", glb, 0)
    length, kind = struct.unpack_from("<II", glb, 12)
    doc = json.loads(glb[20:20 + length])
    bin_length, bin_kind = struct.unpack_from("<II", glb, 20 + length)
    binary = glb[28 + length:28 + length + bin_length]
    assert (magic, version, total, kind, bin_kind) == (0x46546C67, 2, len(glb), 0x4E4F534A, 0x004E4942)
    assert length % 4 == 0 and bin_length % 4 == 0
    return doc, binary


def image_bytes(doc, binary, index):
    view = doc["bufferViews"][doc["images"][index]["bufferView"]]
    return binary[view["byteOffset"]:view["byteOffset"] + view["byteLength"]]


class MaterialVariantTests(unittest.TestCase):
    def setUp(self):
        # Two textures show one cloth image (as the exporter writes one per material), a third shows the skin.
        binary = b"CLOTH" + b"\0\0\0" + b"SKIN"
        self.doc = {
            "asset": {"version": "2.0"},
            "buffers": [{"byteLength": len(binary)}],
            "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 5}, {"buffer": 0, "byteOffset": 8, "byteLength": 4}],
            "images": [{"name": "T_Cloth", "mimeType": "image/jpeg", "bufferView": 0},
                       {"name": "T_Skin", "mimeType": "image/jpeg", "bufferView": 1}],
            "samplers": [{}],
            "textures": [{"sampler": 0, "source": 0}, {"sampler": 0, "source": 0}, {"sampler": 0, "source": 1}],
            "materials": [{"name": "Coat", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}},
                          {"name": "Hood", "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}},
                          {"name": "Skin", "pbrMetallicRoughness": {"baseColorTexture": {"index": 2}}},
                          {"name": "Plain"}],
            "meshes": [{"primitives": [{"attributes": {}, "material": 0}, {"attributes": {}, "material": 2}]},
                       {"primitives": [{"attributes": {}, "material": 1}, {"attributes": {}}]}],
        }
        self.glb = make_glb(self.doc, binary)

    def test_each_variant_recolours_the_materials_showing_its_images(self):
        variants = [("Red", {"T_Cloth": (b"REDCLOTH!", "image/jpeg")}), ("Grey", {"T_Cloth": (b"GREY", "image/png")})]
        doc, binary = read_glb(ImportCharacters.add_material_variants(self.glb, variants))
        self.assertEqual(doc["extensions"]["KHR_materials_variants"]["variants"], [{"name": "Red"}, {"name": "Grey"}])
        self.assertIn("KHR_materials_variants", doc["extensionsUsed"])
        self.assertEqual(doc["buffers"][0]["byteLength"], len(binary))
        names = [m["name"] for m in doc["materials"]]
        self.assertEqual(names, ["Coat", "Hood", "Skin", "Plain", "Coat~Red", "Hood~Red", "Coat~Grey", "Hood~Grey"])
        # One image per variant, however many textures showed the original; the originals untouched.
        self.assertEqual([i["name"] for i in doc["images"]], ["T_Cloth", "T_Skin", "T_Cloth~Red", "T_Cloth~Grey"])
        self.assertEqual(image_bytes(doc, binary, 0), b"CLOTH")
        self.assertEqual(image_bytes(doc, binary, 2), b"REDCLOTH!")
        self.assertEqual(image_bytes(doc, binary, 3), b"GREY")
        self.assertEqual(doc["images"][3]["mimeType"], "image/png")
        for view in doc["bufferViews"]:
            self.assertEqual(view["byteOffset"] % 4, 0)
        red_coat = doc["materials"][4]["pbrMetallicRoughness"]["baseColorTexture"]["index"]
        self.assertEqual(doc["textures"][red_coat]["source"], 2)
        self.assertEqual(doc["textures"][red_coat]["sampler"], 0)
        # Primitives map each variant to their material's copy; the skin and the material-less part have no mapping.
        coat, skin = doc["meshes"][0]["primitives"]
        hood, bare = doc["meshes"][1]["primitives"]
        self.assertEqual(coat["material"], 0)
        self.assertEqual(coat["extensions"]["KHR_materials_variants"]["mappings"],
                         [{"material": 4, "variants": [0]}, {"material": 6, "variants": [1]}])
        self.assertEqual(hood["extensions"]["KHR_materials_variants"]["mappings"],
                         [{"material": 5, "variants": [0]}, {"material": 7, "variants": [1]}])
        self.assertNotIn("extensions", skin)
        self.assertNotIn("extensions", bare)

    def test_the_same_input_gives_the_same_bytes(self):
        variants = [("Red", {"T_Cloth": (b"RED", "image/jpeg")})]
        self.assertEqual(ImportCharacters.add_material_variants(self.glb, variants),
                         ImportCharacters.add_material_variants(self.glb, variants))

    def test_every_variant_in_the_spec_recolours_known_images(self):
        for spec in ImportCharacters.CHARACTERS.values():
            for variant, colours in spec.get("variants", {}).items():
                self.assertNotIn(ImportCharacters.VARIANT_SEPARATOR, variant)
                for key in colours:
                    self.assertIn(key, ImportCharacters.VARIANT_IMAGES, variant)

    def test_every_hat_is_a_closed_profile_over_the_head_with_its_colours(self):
        for spec in ImportCharacters.CHARACTERS.values():
            headwear = spec.get("headwear")
            if not headwear:
                continue
            self.assertIn(headwear["fit"][0], spec["hair"])  # the styles it trims are the file's own
            for name in headwear["hats"]:
                self.assertIn(name, ImportCharacters.HATS)
        for name, hat in ImportCharacters.HATS.items():
            profile = hat["profile"]
            poles = [p for p in profile if p[0] == 0 and p[1] == 0]
            self.assertEqual(len(poles), 1, name)  # one pole: the crown's top
            self.assertEqual(poles[0][2], max(p[2] for p in profile), name)
            self.assertTrue(all(p[1] >= 0 and p[0] >= 0 for p in profile), name)  # never inside the head's outline
            self.assertTrue(all(p[3] in hat["colours"] for p in profile), name)
            self.assertGreater(hat["rim"] + min(p[2] for p in profile), 0.0, name)  # above the eyes
            self.assertLess(hat["rim"], ImportCharacters.HAIR_UNDER_ABOVE + max(h["rim"] for h in ImportCharacters.HATS.values()))

    def test_the_witchs_clothes_hang_in_order_and_her_colours_are_colours(self):
        spec = ImportCharacters.CHARACTERS["Witch.glb"]
        witch = spec["witch"]
        self.assertIn("Hair_Long", spec["hair"])  # the hood is shaped round it
        # The skirt to the ground, the overskirt over it to below the knees, the shawl's point above the waist's cord at
        # the back (below it in front: its ends), the scarf's ends on the chest.
        self.assertLess(witch["hem"], 0.1)
        self.assertLess(witch["hem"] + 0.2, witch["over_hem"])
        self.assertLess(witch["over_hem"], witch["shawl_point"])
        self.assertLess(witch["shawl_point"], witch["shawl_ends"])
        self.assertLess(witch["shawl_ends"], witch["scarf_end"] + 0.1)
        self.assertGreater(witch["waist"], 0.95)
        for name in ("dress", "burlap", "skirt", "overskirt", "cord", "shawl", "hood", "scarf"):
            self.assertEqual(len(witch[name]), 3, name)
            self.assertTrue(all(0.0 <= c <= 1.0 for c in witch[name]), name)
        self.assertTrue(all(0.0 < c <= 1.0 for c in spec["hair_colour"]))
        self.assertGreater(spec["age"], 0.0)

    def test_every_cloak_reaches_below_the_knees_in_a_colour_round_parts_of_the_outfits(self):
        cloaks = {name: spec["cloak"] for name, spec in ImportCharacters.CHARACTERS.items() if "cloak" in spec}
        self.assertEqual(set(cloaks), {"Thief.glb", "Male.glb", "Female.glb"})
        for name, cloak in cloaks.items():
            self.assertTrue(0.3 < cloak["hem"] < 0.5, name)  # below the knees, above the boots' tops
            self.assertEqual(len(cloak["colour"]), 3, name)
            self.assertTrue(all(0.0 < c <= 1.0 for c in cloak["colour"]), name)
            around = cloak.get("around", ImportCharacters.CLOAK_AROUND)
            self.assertIn("Ranger_Body", around, name)
            self.assertTrue(all(part.startswith(("Ranger_", "Peasant_")) for part in around), name)
        self.assertTrue(0.5 < ImportCharacters.CLOAK_FOLLOW <= 1.0)

    def test_every_hair_style_grows_from_a_style_of_its_file_and_hangs_down_the_back(self):
        styled = {name: spec for name, spec in ImportCharacters.CHARACTERS.items() if "styles" in spec}
        self.assertEqual(set(styled), {"Male.glb", "Female.glb"})
        for name, spec in styled.items():
            for style, s in spec["styles"].items():
                self.assertTrue(style.startswith("Hair_"), style)
                base = s.get("from", s.get("cap"))
                self.assertIn(base, spec["hair"], (name, style))  # the pack's style it is made from
                if "from" in s:  # a tonsure: a patch a few centimetres across
                    self.assertTrue(0.03 < s["radius"] < 0.08, style)
                else:  # a tail: tied on the back of the head, ending above the hips
                    self.assertTrue(0.0 <= s["tie"] <= 1.0, style)
                    self.assertTrue(0.9 < s["end"] < 1.45, style)
                    self.assertTrue(0.01 < s["radius"] < 0.05, style)
                    self.assertTrue(set(s["over"]) <= set(ImportCharacters.TAIL_OVER), style)


if __name__ == "__main__":
    unittest.main()
