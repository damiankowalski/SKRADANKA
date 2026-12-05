"""Asset library tests: the scan of every kind, decisions, sound candidates' feedback, queries and the page's
server. Python's standard library only (CTest Tools.AssetLibrary, Tools/AssetLibrary/README.md)."""

import json
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import library  # noqa: E402
import server  # noqa: E402


def fake_series(root, name="test"):
    """An AudioGen series with two clips, one already rated, as generate.py and review.py leave it."""
    series = Path(root) / name
    series.mkdir(parents=True)
    for stem in ("door_1000", "door_1001"):
        with wave.open(str(series / f"{stem}.wav"), "wb") as handle:
            handle.setnchannels(1)
            handle.setsampwidth(2)
            handle.setframerate(8000)
            handle.writeframes(b"\x00\x00" * 800)
    clips = [{"sound": "door", "file": f"{stem}.wav", "raw": f"{stem}_raw.wav", "game_name": "Door", "prompt": "a door",
              "seed": 1000 + n, "checks": {"passed": True, "failures": []}} for n, stem in enumerate(("door_1000", "door_1001"))]
    (series / "series.json").write_text(json.dumps({"series": name, "clips": clips}), encoding="utf-8")
    (series / "feedback.json").write_text(json.dumps({"series": name, "clips": {
        "door_1000": {"decision": "change", "note": "less squeak", "date": "2026-11-28T10:00:00"}}}), encoding="utf-8")
    return series


class ScanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.temp.name) / "out"
        fake_series(cls.out)
        cls.assets = library.scan(audiogen_out=cls.out, decisions_path=Path(cls.temp.name) / "none.json")

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_every_kind_is_found(self):
        kinds = {a["kind"] for a in self.assets}
        self.assertEqual(kinds, set(library.KINDS))
        ids = [a["id"] for a in self.assets]
        self.assertEqual(len(ids), len(set(ids)), "ids are unique")

    def test_the_cast_has_its_pictures_from_four_sides_and_its_places(self):
        cast = [a for a in self.assets if a["kind"] == "character"]
        self.assertIn("character:thief", [a["id"] for a in cast])
        for member in cast:
            self.assertEqual([v["view"] for v in member["views"]], list(library.VIEW_ORDER), member["id"])
            self.assertEqual(member["preview"], member["views"][0]["path"])
            self.assertTrue(member["note"], "a role")
        maid = next(a for a in cast if a["id"] == "character:maid")
        self.assertEqual(maid["location"], "Models/Characters/Female.glb")
        self.assertIn("Scenes/Mission1.pscene: Maid", maid["used_in"])
        self.assertIn("Dress_Overskirt", maid["wears"])
        self.assertTrue(maid["in_game"])
        white = next(a for a in cast if a["id"] == "character:woman_in_white")
        self.assertFalse(white["in_game"], "in no level yet")
        self.assertEqual(library.query(self.assets, kind="character", search="maid")[0]["id"], "character:maid")

    def test_a_character_file_shows_the_cast_made_from_it(self):
        models = {a["id"]: a for a in self.assets if a["kind"] == "model"}
        female = models["model:Female"]
        self.assertIn("the maid", [v["label"] for v in female["views"]])
        self.assertEqual(female["preview"], female["views"][0]["path"])
        self.assertTrue(all(v["path"].endswith("_front.png") for v in female["views"]))
        for model in models.values():
            self.assertTrue(model["preview"], model["id"])  # every file has someone in the cast
        self.assertEqual(library.scan_models({}, cast_path=Path(self.temp.name) / "missing.json")[0]["preview"], "")

    def test_a_missing_cast_file_lists_no_characters(self):
        self.assertEqual(library.scan_characters(Path(self.temp.name) / "missing.json"), [])

    def test_a_prop_has_its_thumbnail_triangles_and_place(self):
        crate = next(a for a in self.assets if a["id"] == "prop:crate_small")
        self.assertEqual(crate["location"], "Models/Props/crate/crate_small.glb")
        self.assertTrue(crate["preview"].endswith("thumbs/crate_small.png"))
        self.assertEqual(len(crate["details"]["triangles"]), 3)

    def test_every_prop_has_an_engine_thumbnail(self):
        # Tools/PropGen/thumbnails.py and its .jsonl render them; a new prop needs its place in the prop lab.
        missing = [a["id"] for a in self.assets if a["kind"] == "prop" and not a["preview"]]
        self.assertEqual(missing, [], "render docs/art/props/Thumbnails.jsonl")

    def test_a_texture_in_the_game_is_accepted_and_a_catalog_one_a_candidate(self):
        textures = [a for a in self.assets if a["kind"] == "texture"]
        self.assertTrue(any(a["in_game"] and a["status"] == "accepted" for a in textures))
        self.assertTrue(all(a["status"] == "candidate" for a in textures if not a["in_game"]))

    def test_where_an_asset_is_used(self):
        thief = next(a for a in self.assets if a["id"] == "model:Thief")
        self.assertTrue(thief["used_in"], "the thief's model is used by scenes and prefabs")

    def test_sound_candidates_carry_the_listening_rooms_verdicts(self):
        door = {a["name"]: a for a in self.assets if a["id"].startswith("sound-candidate:test/")}
        self.assertEqual(door["door_1000"]["status"], "change")
        self.assertEqual(door["door_1000"]["decision_note"], "less squeak")
        self.assertEqual(door["door_1001"]["status"], "candidate")

    def test_queries_filter_by_kind_status_and_words(self):
        chairs = library.query(self.assets, kind="prop", search="chair slatted")
        self.assertEqual([a["id"] for a in chairs], ["prop:chair_slatted"])
        self.assertTrue(all(a["status"] == "change" for a in library.query(self.assets, status="change")))
        self.assertFalse(library.query(self.assets, kind="model", in_game=False))


class DecisionTests(unittest.TestCase):
    def test_decisions_are_saved_validated_and_override_the_default(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "decisions.json"
            out = Path(folder) / "out"
            fake_series(out)
            assets = library.scan(audiogen_out=out, decisions_path=path)
            with self.assertRaisesRegex(ValueError, "no asset"):
                library.set_decision("prop:nothing", "accepted", assets=assets, path=path)
            with self.assertRaisesRegex(ValueError, "status"):
                library.set_decision("prop:crate_small", "maybe", assets=assets, path=path)
            with self.assertRaisesRegex(ValueError, "needs a note"):
                library.set_decision("prop:crate_small", "change", " ", assets=assets, path=path)
            library.set_decision("prop:crate_small", "accepted", "the kitchen yard", assets=assets, path=path)
            saved = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(saved["assets"]["prop:crate_small"]["note"], "the kitchen yard")
            again = {a["id"]: a for a in library.scan(audiogen_out=out, decisions_path=path)}
            self.assertEqual(again["prop:crate_small"]["status"], "accepted")
            self.assertEqual(again["prop:crate_large"]["status"], "candidate")

    def test_a_sound_candidates_decision_reaches_its_series_feedback(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "decisions.json"
            series = fake_series(Path(folder) / "out")
            assets = library.scan(audiogen_out=series.parent, decisions_path=path)
            library.set_decision("sound-candidate:test/door_1001", "archived", assets=assets, path=path)
            library.set_decision("sound-candidate:test/door_1000", "accepted", "better now", assets=assets, path=path)
            feedback = json.loads((series / "feedback.json").read_text(encoding="utf-8"))["clips"]
            self.assertEqual(feedback["door_1001"]["decision"], "reject")
            self.assertEqual(feedback["door_1000"]["decision"], "accept")
            self.assertEqual(feedback["door_1000"]["note"], "better now")


class ServerTests(unittest.TestCase):
    def test_the_page_lists_assets_takes_decisions_and_serves_only_previews(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "decisions.json"
            out = Path(folder) / "out"
            fake_series(out)
            scan = lambda: library.scan(audiogen_out=out, decisions_path=path)
            decide = lambda asset, status, note: library.set_decision(asset, status, note, assets=scan(), path=path)
            httpd = server.ThreadingHTTPServer(("127.0.0.1", 0), server.make_handler(scan, decide))
            threading.Thread(target=httpd.serve_forever, daemon=True).start()
            base = f"http://127.0.0.1:{httpd.server_address[1]}"
            try:
                self.assertIn("Biblioteka", urllib.request.urlopen(base + "/").read().decode("utf-8"))
                assets = json.loads(urllib.request.urlopen(base + "/api/assets").read())["assets"]
                self.assertTrue(any(a["id"] == "prop:barrel_wine" for a in assets))
                thumb = urllib.request.urlopen(base + "/file?path=docs/art/props/thumbs/barrel_wine.png").read()
                self.assertEqual(thumb[:4], b"\x89PNG")
                for bad in ("../../etc/passwd", "Tools/AssetLibrary/library.py", "/etc/hosts", "docs/assets/decisions.json",
                            "DemoProject/Assets/Models/Props/crate/crate_small.glb", "docs/art/../../.git/config"):
                    with self.assertRaises(urllib.error.HTTPError, msg=bad) as error:
                        urllib.request.urlopen(base + "/file?path=" + urllib.request.quote(bad))
                    self.assertEqual(error.exception.code, 404, bad)
                request = urllib.request.Request(base + "/api/decision", method="POST", data=json.dumps(
                    {"id": "prop:bench_long", "status": "archived", "note": ""}).encode("utf-8"))
                self.assertEqual(json.loads(urllib.request.urlopen(request).read())["status"], "archived")
                bad = urllib.request.Request(base + "/api/decision", method="POST",
                                             data=json.dumps({"id": "prop:bench_long", "status": "change"}).encode())
                with self.assertRaises(urllib.error.HTTPError) as error:
                    urllib.request.urlopen(bad)
                self.assertEqual(error.exception.code, 400)
            finally:
                httpd.shutdown()
                httpd.server_close()
            self.assertEqual(json.loads(path.read_text())["assets"]["prop:bench_long"]["status"], "archived")

    def test_previews_are_revalidated_and_sounds_served_in_ranges(self):
        httpd = server.ThreadingHTTPServer(("127.0.0.1", 0), server.make_handler(lambda: [], None))
        threading.Thread(target=httpd.serve_forever, daemon=True).start()
        base = f"http://127.0.0.1:{httpd.server_address[1]}/file?path="
        sound = next((library.REPO / "DemoProject" / "Assets" / "Audio").rglob("*.wav"))
        path = sound.relative_to(library.REPO).as_posix()
        try:
            first = urllib.request.urlopen(base + path)
            whole = first.read()
            self.assertEqual(first.headers["Cache-Control"], "no-cache")
            self.assertEqual(first.headers["Accept-Ranges"], "bytes")
            # Unchanged since the browser's copy: 304 and no body.
            again = urllib.request.Request(base + path, headers={"If-Modified-Since": first.headers["Last-Modified"]})
            with self.assertRaises(urllib.error.HTTPError) as error:
                urllib.request.urlopen(again)
            self.assertEqual(error.exception.code, 304)
            part = urllib.request.urlopen(urllib.request.Request(base + path, headers={"Range": "bytes=4-11"}))
            self.assertEqual(part.status, 206)
            self.assertEqual(part.read(), whole[4:12])
            self.assertEqual(part.headers["Content-Range"], f"bytes 4-11/{len(whole)}")
            tail = urllib.request.urlopen(urllib.request.Request(base + path, headers={"Range": "bytes=-4"})).read()
            self.assertEqual(tail, whole[-4:])
            with self.assertRaises(urllib.error.HTTPError) as error:
                urllib.request.urlopen(urllib.request.Request(base + path, headers={"Range": f"bytes={len(whole)}-"}))
            self.assertEqual(error.exception.code, 416)
        finally:
            httpd.shutdown()
            httpd.server_close()


if __name__ == "__main__":
    unittest.main()
