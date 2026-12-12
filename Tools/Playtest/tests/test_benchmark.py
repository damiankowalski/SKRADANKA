"""The benchmark's report and comparison (Tools/Playtest/benchmark.py) on made-up frame statistics: no runtime."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import benchmark  # noqa: E402


def sample(t, frame_ms, draws, vram=None, gpu=None):
    return {"t": t, "frames": 30, "fps": 1000.0 / frame_ms, "frame_ms": frame_ms, "frame_ms_min": frame_ms - 1,
            "frame_ms_max": frame_ms + 4, "update_ms": 1.0, "render_ms": 2.0, "draws": draws, "triangles": draws * 100,
            "lights": 40, "shadow_views": 3, "left_out_lamps": 2, "cluster_lights_max": 12, "culled": 10, "resident_mb": 500.0, "vram_mb": vram,
            "gpu_ms": gpu, "gpu_passes": {"shadows": 1.0, "fog": 2.0, "prepass": 0.5, "ssao": 0.5, "lighting": frame_ms / 2,
                                     "post": 1.0}}


def write_run(folder, frames, draws, vram):
    folder.mkdir(parents=True)
    perf = [{"t": 0.0, "frames": 0}] + [sample(0.5 * (i + 1), frame, draws, vram, frame - 1) for i, frame in enumerate(frames)]
    (folder / "perf.jsonl").write_text("".join(json.dumps(line) + "\n" for line in perf), encoding="utf-8")
    run = [{"type": "run", "route": "Playtest/Test"},
           {"type": "segment", "index": 1, "label": "the street", "t0": 0.0, "t1": 1.2},
           {"type": "segment", "index": 2, "label": "the manor", "t0": 1.2, "t1": 10.0},
           {"type": "result", "outcome": "done"}]
    (folder / "run.jsonl").write_text("".join(json.dumps(line) + "\n" for line in run), encoding="utf-8")
    (folder / "series.json").write_text(json.dumps({"scene": "Scenes/Stress.pscene", "route": "Playtest/Test"}), encoding="utf-8")


class BenchmarkTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_series_leaves_out_empty_samples_and_finds_the_95th_percentile(self):
        write_run(self.root / "a", [10.0] * 19 + [30.0], 2000, 900.0)
        perf, whole = benchmark.read_series(self.root / "a")
        self.assertEqual(len(perf), 20)
        self.assertEqual(whole["frame"], 10.0)
        self.assertEqual(whole["p95"], 30.0)
        self.assertEqual(whole["worst"], 34.0)
        self.assertEqual(whole["triangles"], 200000)
        self.assertEqual(whole["vram"], 900.0)

    def test_report_has_the_whole_run_and_every_step(self):
        write_run(self.root / "a", [12.0, 14.0, 13.0, 20.0], 2400, None)
        benchmark.report(self.root / "a")
        text = (self.root / "a" / "report.md").read_text(encoding="utf-8")
        self.assertIn("| 13.5 ms |", text)
        self.assertIn("1. the street", text)
        self.assertIn("## The GPU's time by pass", text)
        self.assertIn("2. the manor", text)
        self.assertIn("| - MB |", text)  # no graphics memory reported: a dash, not a crash

    def test_compare_gives_the_change_in_percent(self):
        write_run(self.root / "before", [20.0] * 10, 4000, 1000.0)
        write_run(self.root / "after", [10.0] * 10, 1000, 1000.0)
        table = benchmark.compare(self.root / "before", self.root / "after")
        self.assertIn("| Frame (median) | 20.0 ms | 10.0 ms | -50% |", table)
        self.assertIn("| Draw calls | 4000 | 1000 | -75% |", table)
        self.assertIn("| GPU: lighting | 10.00 ms | 5.00 ms | -50% |", table)
        self.assertIn("| GPU: fog | 2.00 ms | 2.00 ms | +0% |", table)
        self.assertIn("| Graphics memory (max) | 1000 MB | 1000 MB | +0% |", table)


if __name__ == "__main__":
    unittest.main()
