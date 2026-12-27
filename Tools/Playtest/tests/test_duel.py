"""The duel runner's measuring and report (Tools/Playtest/duel.py), on made-up records."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import duel  # noqa: E402


def records(own_error=0.0, seen=1, swap=None):
    """A second of a guard walking along x at 3 m/s and a thief standing; the clients' records with the error given. swap: the
    tick from which the two players have each other's role."""
    first = [[n + 5, n * 0.05, 0, 0, n * 10, 0] for n in range(1, 62)]
    second = [[n + 9, 4, 0, 0, 0, 1 if n == 3 else 0] for n in range(1, 62)]
    server = [{"type": "choosing", "tick": 0}] + ([{"type": "choosing", "tick": swap}] if swap else [])
    server += [{"type": "tick", "tick": n, "clock": 100 + n / 60, "guard": b if swap and n >= swap else a, "thief": a if swap and n >= swap else b}
               for n, (a, b) in enumerate(zip(first, second), 1)]
    server += [{"type": "blow", "by": "guard", "ok": True, "distance": 1.0, "ok_now": False, "distance_now": 1.6, "rewind": 0.15, "said": 0.15},
               {"type": "take"}, {"type": "stash"},
               {"type": "round_end", "ending": "killed", "t": 1.0, "score": 0, "targets": 0, "wounds": 3},
               {"type": "round_end", "ending": "escaped", "t": 2.0, "score": 430, "targets": 1, "wounds": 0},
               {"type": "result", "winner": 1}, {"type": "end"}]
    guard = [{"type": "joined"}] + [{"type": "own", "seq": n + 5, "at": [n * 0.05 + own_error, 0, 0], "yaw": n * 10 + (91 if n == 7 else 0)} for n in range(1, 61)]
    thief = [{"type": "joined"}] + [{"type": "own", "seq": n + 9, "at": [4, 0, 0]} for n in range(1, 61)]
    # The thief sees the guard as he was 6 ticks (100 ms) ago.
    thief += [{"type": "rival", "time": n / 60, "at": [n * 0.05, 0, 0], "clock": 100 + (n + 6) / 60} for n in range(1, 50)]
    for lines in (guard, thief):
        lines += [{"type": "correction", "size": 0.02, "phase": "playing"}, {"type": "correction", "size": 0.3, "phase": "over"},
                  {"type": "correction", "size": 25.0, "phase": "playing"}, {"type": "seen_result", "winner": seen},
                  {"type": "end", "stats": {"bytes_sent": 5000, "bytes_received": 3000}, "rtt": 20}]
    return server, {"guard": guard, "thief": thief}


class Duel(unittest.TestCase):
    def test_measures(self):
        for swap in (None, 30):  # the numbers follow the player, whatever role he has
            match = duel.measure(*records(own_error=0.03, swap=swap))
            guard, thief = match["roles"]["guard"], match["roles"]["thief"]
            self.assertEqual((match["winner"], len(match["rounds"]), match["takes"], match["stashes"]), (1, 2, 1, 1))
            self.assertEqual(len(guard["errors"]), 60)
            self.assertAlmostEqual(max(guard["errors"]), 0.03)
            self.assertEqual(max(thief["errors"]), 0)
            self.assertAlmostEqual(guard["speed"], 3.0)
            self.assertAlmostEqual(guard["turn"], 10 * 360 / 65536 * 60)
            self.assertEqual([round(view, 2) for view in guard["views"] if view], [0.5])
            self.assertEqual(thief["starved"], 1)
            self.assertAlmostEqual(max(thief["drawn"]), 0)
            self.assertAlmostEqual(max(thief["behind"]), 0.3)   # 100 ms at 3 m/s
            self.assertAlmostEqual(max(thief["age"]), 100, places=3)
            self.assertEqual(guard["jumps"], [0.02])            # a new round's jump to the start is not a correction

    def test_nothing_is_read_into_the_time_between_rounds(self):
        self.assertIsNone(duel.between([1.0, 2.0], [[0], [10]], 1.5))
        self.assertEqual(duel.between([1.0, 1.02], [[0], [10]], 1.01), [5])

    def test_turning_is_remembered(self):
        with tempfile.TemporaryDirectory() as folder:
            duel.TURNING, kept = Path(folder) / "duel" / "turning.txt", duel.TURNING
            try:
                logs = [Path(folder) / "guard.log", Path(folder) / "thief.log"]
                logs[0].write_text("[10:00:02.000] [info] turning: speed 195 hand 24 wait 45\n[10:00:05.000] [info] other\n", encoding="utf-8")
                duel.remember_turning(logs)
                self.assertEqual(duel.turning(), (195, 24, 45))
                logs[1].write_text("[10:00:03.000] [info] turning: speed 90 hand 18 wait 180\n", encoding="utf-8")
                duel.remember_turning(logs)
                self.assertEqual(duel.turning(), (90, 18, 180))
                logs[0].write_text("", encoding="utf-8")
                logs[1].write_text("", encoding="utf-8")
                duel.remember_turning(logs)
                self.assertEqual(duel.turning(), (90, 18, 180))
                duel.TURNING.write_text("18", encoding="utf-8")
                self.assertIsNone(duel.turning())
            finally:
                duel.TURNING = kept

    def test_problems(self):
        run = {"seed": 1, "exits": {"server": 0, "guard": 0, "thief": 0}, "errors": [], "timed_out": False, "wall": 3}
        self.assertEqual(duel.problems_of(run, duel.measure(*records())), [])
        self.assertTrue(duel.problems_of(run, duel.measure(*records(seen=2))))
        self.assertTrue(duel.problems_of({**run, "timed_out": True}, duel.measure(*records())))
        self.assertTrue(duel.problems_of({**run, "exits": {"server": 1}}, duel.measure([], {})))

    def test_report(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder)
            runs = [{"seed": seed, "exits": {"server": 0, "guard": 0, "thief": 0}, "errors": [], "timed_out": False, "wall": 3}
                    for seed in (1, 2)]
            server, clients = records()
            (out / "runs" / "seed001").mkdir(parents=True)
            for name, lines in {"server": server, **clients}.items():
                (out / "runs" / "seed001" / f"{name}.jsonl").write_text("\n".join(map(json.dumps, lines)) + "\n{\"cut", encoding="utf-8")
            (out / "series.json").write_text(json.dumps({"date": "", "commit": "", "platform": "", "config": "", "ping": 0, "jitter": 0,
                                                         "loss": 0, "rewind": 0.2, "round_time": 90, "jobs": 1, "wall": 3, "runs": runs}), encoding="utf-8")
            report, ok = duel.write_report(out)  # the second match left no records
            self.assertFalse(ok)
            self.assertIn("**1 of 2**", report.read_text(encoding="utf-8"))
            self.assertIn("1 of 1 would have missed", report.read_text(encoding="utf-8"))

    def test_blows(self):
        near = {"by": "guard", "ok": True, "distance": 1.0, "ok_now": True, "distance_now": 1.1, "said": 0.1}
        far = {"by": "guard", "ok": False, "why": "far", "distance": 1.4, "ok_now": False, "distance_now": 1.9, "said": 0.25}
        rewound = "\n".join(duel.blow_lines([near, {**near, "ok_now": False, "distance_now": 1.7}, far, far, {**far, "by": "thief"}], "guard", 0.2))
        self.assertIn("Blows of the sword: 4, of them without effect 2 = 50% (far 2)", rewound)
        self.assertIn("older than the 200 ms allowed in 2 of 4", rewound)
        self.assertIn("140 / 170 cm away", rewound)
        self.assertIn("1 of 2 would have missed", rewound)
        self.assertIn("the server's present", duel.blow_lines([near], "guard", 0)[0])
        self.assertEqual(len(duel.blow_lines([near], "thief", 0.2)), 1)


if __name__ == "__main__":
    unittest.main()
