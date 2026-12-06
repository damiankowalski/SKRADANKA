"""ArtStudio tests: the store (versions, statuses, final pictures with provenance), requests turned into mflux runs,
the queue on a fake mflux, the translation's parsing and the page's server. Python's standard library only, no model
(CTest Tools.ArtStudio, Tools/ArtStudio/README.md)."""

import json
import os
import struct
import sys
import tempfile
import textwrap
import threading
import time
import unittest
import urllib.error
import urllib.request
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from artstudio import runner, translate  # noqa: E402
from artstudio.jobs import JobQueue  # noqa: E402
from artstudio.server import Studio, serve  # noqa: E402
from artstudio.store import Store, StoreError, png_size  # noqa: E402

CONFIG = json.loads((HERE / "config.json").read_text(encoding="utf-8"))


def write_png(path, width=32, height=48):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + b"\x80\x60\x40" * width for _ in range(height))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


FAKE_MFLUX = textwrap.dedent("""\
    import struct, sys, time, zlib
    from pathlib import Path
    args = sys.argv[1:]
    def value(flag, default=None):
        return args[args.index(flag) + 1] if flag in args else default
    seeds, i = [], args.index("--seed") + 1
    while i < len(args) and not args[i].startswith("--"):
        seeds.append(args[i]); i += 1
    out = Path(value("--output"))
    Path(out.parent / "args.txt").write_text("\\n".join(args))
    if "--fail" in value("--prompt", ""):
        print("Error: out of memory"); sys.exit(3)
    width, height = int(value("--width", 40)), int(value("--height", 24))
    for seed in seeds:
        for step in range(1, 3):
            print(f" {step}/2 [00:01<00:01]", end="\\r", flush=True)
            time.sleep(float(value("--steps", "0")) / 1000)
        target = out if len(seeds) == 1 else out.with_stem(out.stem + "_seed_" + seed)
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
        raw = b"".join(b"\\x00" + b"\\x10\\x20\\x30" * width for _ in range(height))
        target.write_bytes(b"\\x89PNG\\r\\n\\x1a\\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
        print(f"INFO: Image saved successfully at: {target}", flush=True)
""")


class StudioCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.store = Store(self.root / "home")
        self.repo = self.root / "repo"
        self.repo.mkdir()

    def tearDown(self):
        os.environ.pop("ARTSTUDIO_MFLUX_BIN", None)
        self.temp.cleanup()

    def picture(self, **record):
        source = self.root / "source.png"
        write_png(source)
        base = {"op": "generate", "kind": "painting", "model": "z-image-turbo", "prompt": "a tavern",
                "prompt_en": "a tavern", "prompt_pl": "karczma", "seed": 5, "steps": 9, "quantize": 8}
        base.update(record)
        return self.store.add(source, base)

    def fake_mflux(self):
        folder = self.root / "bin"
        folder.mkdir(exist_ok=True)
        script = folder / "fake.py"
        script.write_text(FAKE_MFLUX, encoding="utf-8")
        for model in CONFIG["models"].values():
            for key in ("generate", "edit"):
                if key in model:
                    tool = folder / model[key]
                    tool.write_text(f"#!{sys.executable}\nexec(open({str(script)!r}).read())\n", encoding="utf-8")
                    tool.chmod(0o755)
        os.environ["ARTSTUDIO_MFLUX_BIN"] = str(folder)


class StoreTests(StudioCase):
    def test_a_picture_is_stored_with_its_size_and_is_its_own_root(self):
        record = self.picture()
        self.assertEqual((record["width"], record["height"]), (32, 48))
        self.assertEqual(record["root"], record["id"])
        self.assertEqual(png_size(self.store.path(record["id"])), (32, 48))
        self.assertEqual(self.store.all()[0]["id"], record["id"])

    def test_versions_share_the_root_and_the_lineage_runs_from_the_first(self):
        first = self.picture()
        second = self.picture(op="edit", parent=first["id"])
        third = self.picture(op="edit", parent=second["id"])
        self.assertEqual(third["root"], first["id"])
        self.assertEqual([r["id"] for r in self.store.lineage(third["id"])], [first["id"], second["id"], third["id"]])

    def test_favourite_status_and_note_change_but_nothing_else_does(self):
        record = self.picture()
        updated = self.store.update(record["id"], favourite=1, status="later", note="  ciemniej ")
        self.assertEqual((updated["favourite"], updated["status"], updated["note"]), (True, "later", "ciemniej"))
        with self.assertRaises(StoreError):
            self.store.update(record["id"], seed=1)
        with self.assertRaises(StoreError):
            self.store.update(record["id"], status="final")
        rejected = self.store.update(record["id"], status="rejected")
        self.assertTrue(self.store.path(rejected["id"]).is_file())  # rejecting never deletes

    def test_bad_ids_never_reach_the_file_system(self):
        for bad in ("../x", "", "20261206-120000-zzzz", "x.png"):
            with self.assertRaises(StoreError):
                self.store.path(bad)

    def test_final_copies_the_picture_into_the_game_with_every_step_of_its_provenance(self):
        first = self.picture()
        edited = self.picture(op="edit", parent=first["id"], model="flux2-klein-4b", prompt="add a cat. Keep the rest.")
        record = self.store.finalize(edited["id"], "karczma_kot", self.repo, CONFIG)
        target = self.repo / CONFIG["finals_dir"] / "karczma_kot.png"
        self.assertTrue(target.is_file())
        self.assertEqual(record["status"], "final")
        self.assertEqual(record["final"]["path"], f"{CONFIG['finals_dir']}/karczma_kot.png")
        provenance = json.loads(target.with_suffix(".json").read_text(encoding="utf-8"))
        self.assertEqual([s["op"] for s in provenance["steps"]], ["generate", "edit"])
        self.assertEqual(provenance["steps"][1]["model"], "black-forest-labs/FLUX.2-klein-4B")
        self.assertEqual(provenance["steps"][1]["license"], "Apache-2.0")
        self.assertEqual(provenance["steps"][0]["revision"], CONFIG["models"]["z-image-turbo"]["revision"])
        # The same picture may be saved again under its name; another picture may not take the name.
        self.store.finalize(edited["id"], "karczma_kot", self.repo, CONFIG)
        with self.assertRaises(StoreError):
            self.store.finalize(first["id"], "karczma_kot", self.repo, CONFIG)
        for bad in ("Karczma", "a", "z spacją", "../x"):
            with self.assertRaises(StoreError):
                self.store.finalize(first["id"], bad, self.repo, CONFIG)


class PrepareTests(StudioCase):
    def test_a_series_adds_the_kinds_style_and_one_seed_per_variant(self):
        run = runner.prepare({"op": "generate", "kind": "portrait", "prompt_en": "an old mayor", "variants": 3,
                              "seed": 100}, CONFIG, self.store)
        self.assertEqual(run["seeds"], [100, 101, 102])
        args = run["args"]
        self.assertEqual(args[0], "mflux-generate-z-image-turbo")
        prompt = args[args.index("--prompt") + 1]
        self.assertTrue(prompt.startswith("an old mayor. An oil portrait"))
        self.assertIn("oil portrait", prompt)
        self.assertEqual(args[args.index("--width") + 1], "832")
        self.assertIn(args[args.index("--model") + 1], (str(runner.model_path(CONFIG, "z-image-turbo")),
                                                         str(runner.saved_model(CONFIG, "z-image-turbo"))))
        bare = runner.prepare({"op": "generate", "kind": "portrait", "prompt_en": "x", "style": False}, CONFIG, self.store)
        self.assertEqual(bare["args"][bare["args"].index("--prompt") + 1], "x")

    def test_an_edit_runs_klein_on_the_source_and_keeps_the_rest(self):
        source = self.picture()
        run = runner.prepare({"op": "edit", "source": source["id"], "prompt_en": "Add a cat."}, CONFIG, self.store)
        args = run["args"]
        self.assertEqual(args[0], "mflux-generate-flux2-edit")
        self.assertEqual(args[args.index("--image-paths") + 1], str(self.store.path(source["id"])))
        self.assertTrue(args[args.index("--prompt") + 1].endswith(CONFIG["edit_suffix"]))
        self.assertEqual(run["record"]["parent"], source["id"])

    def test_a_variation_keeps_the_sources_prompt_and_size(self):
        source = self.picture()
        run = runner.prepare({"op": "variation", "source": source["id"], "strength": 0.6}, CONFIG, self.store)
        args = run["args"]
        self.assertEqual(args[args.index("--image-strength") + 1], "0.6")
        self.assertEqual(args[args.index("--prompt") + 1], "a tavern")
        self.assertEqual((args[args.index("--width") + 1], args[args.index("--height") + 1]), ("32", "48"))

    def test_bad_requests_say_what_is_wrong(self):
        source = self.picture()
        for params in ({"op": "generate", "prompt_en": ""},
                       {"op": "generate", "prompt_en": "x", "variants": 9},
                       {"op": "generate", "prompt_en": "x", "width": 1000},
                       {"op": "generate", "prompt_en": "x", "kind": "nope"},
                       {"op": "edit", "source": source["id"], "prompt_en": ""},
                       {"op": "variation", "source": source["id"], "strength": 2},
                       {"op": "edit", "source": "20261206-120000-abcd", "prompt_en": "x"},
                       {"op": "delete"}):
            with self.assertRaises(StoreError, msg=str(params)):
                runner.prepare(params, CONFIG, self.store)

    def test_a_saved_model_counts_only_when_saved_from_the_pinned_revision(self):
        saved = self.root / "saved"
        saved.mkdir()
        config = json.loads(json.dumps(CONFIG))
        model = config["models"]["z-image-turbo"]
        model["saved"] = str(saved)
        info = {"quantize": 8, "upstream": {"repo_id": model["id"], "revision": model["revision"]}}
        (saved / "mflux_model.json").write_text(json.dumps(info), encoding="utf-8")
        self.assertEqual(runner.model_args(config, "z-image-turbo")[:2], ["--model", str(saved)])
        self.assertNotIn("-q", runner.model_args(config, "z-image-turbo"))
        info["upstream"]["revision"] = "another"
        (saved / "mflux_model.json").write_text(json.dumps(info), encoding="utf-8")
        args = runner.model_args(config, "z-image-turbo")
        self.assertEqual((args[1], args[-1]), (str(runner.model_path(config, "z-image-turbo")), "8"))

    def test_progress_reads_mflux_lines(self):
        self.assertEqual(runner.progress(" 75%|███  | 3/4 [00:32<00:10, 10.27s/it]"), (3, 4))
        self.assertIsNone(runner.progress("INFO: loading"))


@unittest.skipIf(os.name == "nt", "the fake mflux is a script with a shebang; generation is Mac-only anyway")
class RunTests(StudioCase):
    def test_a_series_of_three_becomes_three_pictures(self):
        self.fake_mflux()
        run = runner.prepare({"op": "generate", "kind": "free", "prompt_en": "a cat", "variants": 3, "seed": 7},
                             CONFIG, self.store)
        lines = []
        records = runner.execute(run, CONFIG, self.store, on_line=lines.append)
        self.assertEqual([r["seed"] for r in records], [7, 8, 9])
        self.assertEqual(records[0]["width"], 1024)
        self.assertTrue(any("Image saved" in line for line in lines))
        self.assertFalse(any((self.store.home / "tmp").iterdir()))  # the work folder is gone

    def test_one_picture_and_a_failed_run(self):
        self.fake_mflux()
        source = self.picture()
        run = runner.prepare({"op": "edit", "source": source["id"], "prompt_en": "add a cat"}, CONFIG, self.store)
        (record,) = runner.execute(run, CONFIG, self.store)
        self.assertEqual(record["root"], source["id"])
        failing = runner.prepare({"op": "generate", "prompt_en": "--fail"}, CONFIG, self.store)
        with self.assertRaises(StoreError):
            runner.execute(failing, CONFIG, self.store)

    def test_the_queue_runs_jobs_in_order_and_cancels_a_waiting_one(self):
        self.fake_mflux()
        queue = JobQueue(CONFIG, self.store)
        first = queue.submit({"op": "generate", "prompt_en": "one", "variants": 2, "steps": 50})
        second = queue.submit({"op": "generate", "prompt_en": "two"})
        third = queue.submit({"op": "generate", "prompt_en": "three"})
        queue.cancel(second.id)
        deadline = time.time() + 30
        while time.time() < deadline and third.state not in ("done", "failed"):
            time.sleep(0.05)
        self.assertEqual((first.state, second.state, third.state), ("done", "cancelled", "done"), first.error)
        self.assertEqual(len(first.outputs), 2)
        self.assertEqual(first.image, 2)
        self.assertLess(first.ended, third.ended + "~")


class TranslateTests(unittest.TestCase):
    def test_the_answer_is_joined_from_its_sentences(self):
        body = json.dumps([[["An old mayor. ", "Stary burmistrz. ", None], ["By a candle.", "Przy świecy.", None]],
                           None, "pl"])
        self.assertEqual(translate.parse_response(body), "An old mayor. By a candle.")
        with self.assertRaises(translate.TranslationError):
            translate.parse_response("<html>")

    def test_no_network_says_to_type_english(self):
        def offline(request, timeout):
            self.assertEqual(request.get_method(), "POST")
            self.assertNotIn("burmistrz", request.full_url)  # the text goes in the body, not the address
            raise urllib.error.URLError("offline")
        with self.assertRaises(translate.TranslationError):
            translate.translate_pl_en("stary burmistrz offline", opener=offline)


class ServerTests(StudioCase):
    def setUp(self):
        super().setUp()
        self.studio = Studio(CONFIG, self.store, self.repo, translator=lambda text: "EN:" + text)
        self.server = serve(self.studio, 0)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        super().tearDown()

    def call(self, path, body=None):
        data = None if body is None else json.dumps(body).encode("utf-8")
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", data=data,
                                         headers={"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=10) as response:
                return response.status, response.read()
        except urllib.error.HTTPError as error:
            with error:
                return error.code, error.read()

    def test_the_page_the_state_and_a_picture_are_served(self):
        record = self.picture()
        status, page = self.call("/")
        self.assertEqual(status, 200)
        self.assertIn("Pracownia".encode(), page)
        status, body = self.call("/api/state")
        state = json.loads(body)
        self.assertEqual(state["images"][0]["id"], record["id"])
        self.assertEqual(len(state["kinds"]), len(CONFIG["kinds"]))
        status, png = self.call(f"/img/{record['id']}.png")
        self.assertEqual((status, png[:4]), (200, b"\x89PNG"))
        self.assertEqual(self.call("/img/../config.json")[0], 404)
        self.assertEqual(self.call("/api/ping")[0], 200)

    def test_translate_favourite_final_and_errors_go_through_the_api(self):
        record = self.picture()
        status, body = self.call("/api/translate", {"text": "kot"})
        self.assertEqual(json.loads(body), {"en": "EN:kot"})
        status, body = self.call("/api/image", {"id": record["id"], "favourite": True})
        self.assertTrue(json.loads(body)["favourite"])
        status, body = self.call("/api/final", {"id": record["id"], "name": "kot_na_stole"})
        self.assertEqual(status, 200)
        self.assertTrue((self.repo / CONFIG["finals_dir"] / "kot_na_stole.png").is_file())
        status, body = self.call("/api/generate", {"kind": "painting", "prompt_en": ""})
        self.assertEqual(status, 400)
        self.assertIn("pusty", json.loads(body)["error"])
        self.assertEqual(self.call("/api/nothing", {})[0], 404)


if __name__ == "__main__":
    unittest.main()
