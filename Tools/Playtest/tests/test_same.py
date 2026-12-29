"""The comparison of two recordings (Tools/Playtest/same.py)."""

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import same  # noqa: E402


def frames(*rows):
    return [json.dumps({"frame": i + 1, "camera": camera, "calls": calls}) for i, (camera, calls) in enumerate(rows)]


class Same(unittest.TestCase):
    def test_what_is_told(self):
        before = frames(("1", ["ui.text(a)"]), ("2", ["ui.text(a)", "anim.play(Walk)"]))
        self.assertIsNone(same.difference(before, before))
        self.assertEqual(same.difference(before, frames(("1", ["ui.text(a)"]), ("2.0000001", []))), "frame 2: camera 2 became 2.0000001")
        self.assertEqual(same.difference(before, frames(("1", ["ui.text(a)"]), ("2", ["ui.text(a)", "anim.play(Run)"]))),
                         "frame 2: anim.play(Walk) became anim.play(Run)")
        self.assertEqual(same.difference(before, frames(("1", ["ui.text(a)"]), ("2", ["ui.text(a)"]))), "frame 2: 2 became 1")
        self.assertEqual(same.difference(before, before[:1]), "2 frames became 1")

    def test_steps(self):
        self.assertEqual(same.keys(("W+Q", 1.5), "Space", 0.5, (10, 20)),
                         [{"hold": "W+Q", "seconds": 1.5}, {"press": "Space"}, {"wait": 0.5}, {"move": [10, 20]}])


if __name__ == "__main__":
    unittest.main()
