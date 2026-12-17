"""AudioGen tests: the checks, the listening room's feedback, promotion and the model allow-list. No model, no
PyTorch, no Apple Silicon (run by CTest as Tools.AudioGen, Tools/AudioGen/README.md)."""

import json
import math
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import eleven  # noqa: E402
import generate  # noqa: E402
import lab  # noqa: E402
import promote  # noqa: E402
import review  # noqa: E402
from audiogen import checks  # noqa: E402
from audiogen import clean  # noqa: E402
from audiogen import model  # noqa: E402

RATE = 44100


def sine(freq=997.0, seconds=1.0, amplitude=1.0, rate=RATE, phase=0.0):
    t = np.arange(int(seconds * rate)) / rate
    return (amplitude * np.sin(2 * np.pi * freq * t + phase)).astype(np.float32)[None, :]


def noise(seconds=1.0, amplitude=0.3, seed=1, channels=1):
    rng = np.random.default_rng(seed)
    return (amplitude * rng.standard_normal((channels, int(seconds * RATE)))).astype(np.float32)


def step(seconds=0.3, seed=2):
    """A footstep-like burst: noise with a fast decay, after a short silence."""
    burst = noise(seconds, 0.6, seed) * np.exp(-np.arange(int(seconds * RATE)) / (RATE * 0.03))
    return np.concatenate([np.zeros((1, int(0.2 * RATE)), np.float32), burst.astype(np.float32)], axis=1)


class LoudnessTests(unittest.TestCase):
    def test_a_full_scale_997_hz_sine_is_minus_3_lufs(self):
        # The reference point of ITU-R BS.1770 (and EBU Tech 3341): one channel, 0 dBFS sine at 997 Hz.
        self.assertAlmostEqual(checks.loudness_lufs(sine(seconds=5), RATE), -3.01, delta=0.05)

    def test_loudness_follows_the_gain(self):
        quieter = checks.loudness_lufs(sine(seconds=5, amplitude=0.1), RATE)
        self.assertAlmostEqual(quieter, -23.01, delta=0.05)

    def test_silence_has_no_loudness(self):
        self.assertEqual(checks.loudness_lufs(np.zeros((1, RATE * 2), np.float32), RATE), -math.inf)

    def test_a_clip_shorter_than_one_block_still_has_a_loudness(self):
        self.assertAlmostEqual(checks.loudness_lufs(sine(seconds=0.2), RATE), -3.01, delta=0.3)

    def test_true_peak_sees_between_the_samples(self):
        # A sine at a quarter of the rate, 45 degrees off: every sample is at 0.707, the wave itself reaches 1.0.
        audio = sine(freq=RATE / 4, seconds=0.4, phase=math.pi / 4)  # a whole number of periods
        self.assertAlmostEqual(checks.db(float(np.max(np.abs(audio)))), -3.01, delta=0.05)
        self.assertAlmostEqual(checks.true_peak(audio), 0.0, delta=0.1)


class CheckTests(unittest.TestCase):
    def test_a_good_effect_passes(self):
        audio = checks.prepare(step(), RATE, "effect")
        measures, failures = checks.check(audio, RATE, "effect", (0.1, 1.0))
        self.assertEqual(failures, [], measures)
        self.assertAlmostEqual(measures["true_peak_dbtp"], -3.0, delta=0.05)
        self.assertLess(measures["lead_silence"], 0.05)

    def test_a_silent_clip_is_rejected(self):
        _, failures = checks.check(np.zeros((1, RATE), np.float32), RATE, "effect")
        self.assertIn("silent or empty", failures)

    def test_a_clipped_clip_is_rejected(self):
        _, failures = checks.check(np.clip(sine(amplitude=1.5), -1, 1), RATE, "effect")
        self.assertTrue(any(f.startswith("clipped") for f in failures), failures)

    def test_a_stereo_effect_is_rejected(self):
        _, failures = checks.check(np.repeat(sine(amplitude=0.3), 2, axis=0), RATE, "effect")
        self.assertIn("a 3D effect must be mono", failures)

    def test_silence_before_the_sound_is_rejected(self):
        _, failures = checks.check(step() * 0.5, RATE, "effect")
        self.assertTrue(any("silence before" in f for f in failures), failures)

    def test_the_length_is_checked(self):
        _, failures = checks.check(sine(seconds=2, amplitude=0.3), RATE, "effect", (0.1, 1.0))
        self.assertTrue(any("long, not" in f for f in failures), failures)

    def test_an_ambience_is_brought_to_its_loudness(self):
        audio = checks.prepare(noise(seconds=20, channels=2, amplitude=0.05), RATE, "ambience", loop=True)
        measures, failures = checks.check(audio, RATE, "ambience", (15, 20), loop=True)
        self.assertEqual(failures, [], measures)
        self.assertAlmostEqual(measures["lufs"], -30.0, delta=0.3)


    def test_a_template_may_set_its_own_loudness_range(self):
        quiet = checks.normalise(noise(seconds=10, amplitude=0.05), RATE, -35.0, -3.0)
        _, failures = checks.check(quiet, RATE, "ambience")
        self.assertTrue(any(f.startswith("loudness") for f in failures), failures)
        _, failures = checks.check(quiet, RATE, "ambience", lufs_range=(-38.0, -27.0))
        self.assertFalse(any(f.startswith("loudness") for f in failures), failures)

class LoopTests(unittest.TestCase):
    def test_a_crossfaded_loop_has_no_seam(self):
        looped = checks.make_loop(noise(seconds=10, channels=2), RATE)
        self.assertLess(checks.loop_seam(looped), checks.LOOP_SEAM_DB)
        self.assertEqual(looped.shape[1], 8 * RATE)

    def test_a_seamless_loop_measures_a_finite_seam(self):
        # The last sample equals the first: no jump. The measure is written to JSON (the listening room reads it), so it
        # must be a number, not -inf.
        wave = sine(freq=50.0, seconds=0.2, amplitude=0.5)
        wave[..., -1] = wave[..., 0]
        seam = checks.loop_seam(wave)
        self.assertTrue(math.isfinite(seam))
        self.assertEqual(seam, checks.SEAM_FLOOR_DB)
        measures, _ = checks.check(wave, RATE, "ambience", loop=True)
        json.dumps(measures, allow_nan=False)

    def test_a_cut_through_a_low_tone_jumps(self):
        # 10.25 periods of a slow wave: the end is at the crest, the start at zero.
        cut = sine(freq=41.0, seconds=0.25, amplitude=0.5)
        self.assertGreater(checks.loop_seam(cut), checks.LOOP_SEAM_DB)
        _, failures = checks.check(cut, RATE, "ambience", loop=True)
        self.assertTrue(any("seam" in f for f in failures), failures)


class FileTests(unittest.TestCase):
    def test_a_written_clip_reads_back(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.wav"
            checks.write_wav(path, sine(amplitude=0.5), RATE)
            audio, rate = checks.read_wav(path)
            self.assertEqual(rate, RATE)
            self.assertEqual(audio.shape, (1, RATE))
            self.assertAlmostEqual(float(np.max(audio)), 0.5, delta=0.001)

    def test_a_broken_file_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            good = Path(folder) / "good.wav"
            checks.write_wav(good, sine(amplitude=0.5), RATE)
            truncated = Path(folder) / "truncated.wav"
            truncated.write_bytes(good.read_bytes()[:30])
            garbage = Path(folder) / "garbage.wav"
            garbage.write_bytes(b"this is not a wave file at all" * 10)
            for path in (truncated, garbage, Path(folder) / "missing.wav"):
                measures, failures = checks.check_file(path, "effect")
                self.assertEqual(measures, {})
                self.assertTrue(failures and failures[0].startswith("unreadable"), (path.name, failures))


class FirstEventTests(unittest.TestCase):
    def test_the_first_of_two_steps_is_kept_with_its_decay(self):
        one = step(seed=3)[:, int(0.2 * RATE):]
        two = np.concatenate([one, np.zeros((1, int(0.4 * RATE)), np.float32), one], axis=1)
        first = generate.first_event(two, RATE)
        self.assertGreater(first.shape[1], int(0.15 * RATE))
        self.assertLess(first.shape[1], int(0.4 * RATE))


def make_series(folder, clips):
    """A fake series: finished clips (sines) and series.json with what generate.py writes."""
    series = Path(folder) / "out" / "test"
    series.mkdir(parents=True)
    records = []
    for name, game_name, passed in clips:
        checks.write_wav(series / f"{name}.wav", sine(amplitude=0.5, seconds=0.3), RATE)
        records.append({"sound": name.rsplit("_", 1)[0], "file": f"{name}.wav", "raw": f"{name}_raw.wav",
                        "game_name": game_name, "prompt": f"prompt of {name}", "seed": int(name.rsplit("_", 1)[1]),
                        "model": "m", "license": "l",
                        "checks": {"measures": {}, "failures": [] if passed else ["too quiet"], "passed": passed}})
    (series / "series.json").write_text(json.dumps({"series": "test", "clips": records}), encoding="utf-8")
    return series


class FeedbackTests(unittest.TestCase):
    def test_verdicts_are_saved_and_validated(self):
        with tempfile.TemporaryDirectory() as folder:
            series = make_series(folder, [("door_1000", "Door", True)])
            with self.assertRaisesRegex(ValueError, "no clip"):
                review.set_verdict(series, "door_9999", "accept", "")
            with self.assertRaisesRegex(ValueError, "decision"):
                review.set_verdict(series, "door_1000", "maybe", "")
            with self.assertRaisesRegex(ValueError, "needs a note"):
                review.set_verdict(series, "door_1000", "change", "  ")
            review.set_verdict(series, "door_1000", "change", "slower, less squeak")
            saved = json.loads((series / "feedback.json").read_text(encoding="utf-8"))
            self.assertEqual(saved["clips"]["door_1000"]["decision"], "change")
            self.assertEqual(saved["clips"]["door_1000"]["note"], "slower, less squeak")
            review.set_verdict(series, "door_1000", None, "")
            self.assertEqual(review.load_feedback(series)["clips"], {})

    def test_the_server_saves_verdicts_and_serves_only_the_series(self):
        with tempfile.TemporaryDirectory() as folder:
            series = make_series(folder, [("door_1000", "Door", True)])
            (Path(folder) / "out" / "secret.wav").write_bytes(b"RIFF")
            server = review.ThreadingHTTPServer(("127.0.0.1", 0), review.make_handler(series))
            threading.Thread(target=server.serve_forever, daemon=True).start()
            base = f"http://127.0.0.1:{server.server_address[1]}"
            try:
                page = urllib.request.urlopen(base + "/").read().decode("utf-8")
                self.assertIn("feedback", page)
                self.assertEqual(urllib.request.urlopen(base + "/audio/door_1000.wav").read()[:4], b"RIFF")
                for path in ("/audio/..%2Fsecret.wav", "/audio/series.json", "/audio/missing.wav"):
                    with self.assertRaises(urllib.error.HTTPError) as error:
                        urllib.request.urlopen(base + path)
                    self.assertEqual(error.exception.code, 404, path)
                request = urllib.request.Request(base + "/feedback", method="POST",
                                                 data=json.dumps({"clip": "door_1000", "decision": "accept",
                                                                  "note": "dobre"}).encode("utf-8"))
                self.assertEqual(json.loads(urllib.request.urlopen(request).read()), {"ok": True})
                bad = urllib.request.Request(base + "/feedback", method="POST",
                                             data=json.dumps({"clip": "door_1000", "decision": "change"}).encode())
                with self.assertRaises(urllib.error.HTTPError) as error:
                    urllib.request.urlopen(bad)
                self.assertEqual(error.exception.code, 400)
            finally:
                server.shutdown()
                server.server_close()
            self.assertEqual(review.load_feedback(series)["clips"]["door_1000"]["note"], "dobre")


class PromoteTests(unittest.TestCase):
    def test_verdicts_are_carried_out(self):
        with tempfile.TemporaryDirectory() as folder:
            series = make_series(folder, [("door_1000", "Door", True), ("door_1001", "Door", True),
                                          ("step_1000", "Footstep", True), ("step_1001", "Footstep", False),
                                          ("wind_1000", "Wind", True), ("wind_1001", "Wind", True)])
            for clip, decision, note in [("door_1000", "accept", "good"), ("door_1001", "accept", ""),
                                         ("step_1000", "reject", ""), ("step_1001", "accept", ""),
                                         ("wind_1000", "change", "less whistling")]:
                review.set_verdict(series, clip, decision, note)
            assets = Path(folder) / "Assets"

            dry = promote.promote(series, assets, dry_run=True)
            self.assertEqual(len(dry["promoted"]), 2)
            self.assertFalse((assets / promote.GENERATED).exists())

            report = promote.promote(series, assets)
            self.assertEqual(report["promoted"], [("door_1000", "Audio/Generated/Door_01.wav"),
                                                  ("door_1001", "Audio/Generated/Door_02.wav")])
            self.assertEqual(report["rejected"], ["step_1000"])
            self.assertEqual([clip for clip, _ in report["refused"]], ["step_1001"])
            self.assertEqual(report["unrated"], ["wind_1001"])
            self.assertEqual([c["note"] for c in report["changes"]], ["less whistling"])

            generated = assets / promote.GENERATED
            self.assertEqual(sorted(p.name for p in generated.iterdir()),
                             ["Door_01.json", "Door_01.wav", "Door_02.json", "Door_02.wav"])
            provenance = json.loads((generated / "Door_01.json").read_text(encoding="utf-8"))
            self.assertEqual(provenance["owner"]["decision"], "accepted")
            self.assertEqual(provenance["owner"]["note"], "good")
            self.assertEqual(provenance["source"], {"series": "test", "file": "door_1000.wav"})
            self.assertEqual(provenance["prompt"], "prompt of door_1000")
            changes = json.loads((series / "changes.json").read_text(encoding="utf-8"))
            self.assertEqual(changes["changes"][0]["clip"], "wind_1000")

            again = promote.promote(series, assets)
            self.assertEqual(again["promoted"], [])
            self.assertEqual(len(again["kept"]), 2)
            self.assertEqual(len(list(generated.glob("*.wav"))), 2)

    def test_a_clip_can_be_accepted_under_another_name(self):
        with tempfile.TemporaryDirectory() as folder:
            series = make_series(folder, [("soft_1000", "Footstep_Soft", True)])
            review.set_verdict(series, "soft_1000", "change", "sounds like gravel: reclassify it")
            assets = Path(folder) / "Assets"
            with self.assertRaisesRegex(ValueError, "not in the series"):
                promote.promote(series, assets, accept_as={"soft_9": "Footstep_Gravel"})
            report = promote.promote(series, assets, accept_as={"soft_1000": "Footstep_Gravel"})
            self.assertEqual(report["promoted"], [("soft_1000", "Audio/Generated/Footstep_Gravel_01.wav")])
            self.assertEqual(report["changes"], [])
            provenance = json.loads((assets / promote.GENERATED / "Footstep_Gravel_01.json").read_text(encoding="utf-8"))
            self.assertEqual(provenance["owner"]["decision"], "accepted as Footstep_Gravel")
            self.assertEqual(provenance["game_name"], "Footstep_Gravel")
            self.assertIn("gravel", provenance["owner"]["note"])

    def test_the_limiter_lets_a_crackling_loop_reach_its_loudness(self):
        rng = np.random.default_rng(4)
        body = 0.01 * rng.standard_normal((1, 20 * RATE)).astype(np.float32)
        body[0, ::RATE // 3] = 0.9  # pops three times a second
        plain = checks.prepare(body, RATE, "ambience", loop=True, mono=True)
        limited = checks.prepare(body, RATE, "ambience", loop=True, mono=True, limiter=True)
        self.assertLess(checks.loudness_lufs(plain, RATE), -36)
        self.assertAlmostEqual(checks.loudness_lufs(limited, RATE), -30.0, delta=1.0)
        self.assertLessEqual(checks.true_peak(limited), -3.0)

    def test_nothing_happens_before_the_owner_listened(self):
        with tempfile.TemporaryDirectory() as folder:
            series = make_series(folder, [("door_1000", "Door", True)])
            with self.assertRaisesRegex(FileNotFoundError, "has not listened"):
                promote.promote(series, Path(folder) / "Assets")


class CleanTests(unittest.TestCase):
    def rms_db(self, audio):
        return 20 * math.log10(float(np.sqrt(np.mean(np.asarray(audio, dtype=np.float64) ** 2))) + 1e-12)

    def test_the_high_pass_takes_out_rumble_and_keeps_the_sound(self):
        rumble, tone = sine(freq=10.0, seconds=2.0, amplitude=0.5), sine(freq=1000.0, seconds=2.0, amplitude=0.5)
        self.assertLess(self.rms_db(clean.high_pass(rumble, RATE)), self.rms_db(rumble) - 20)
        self.assertAlmostEqual(self.rms_db(clean.high_pass(tone, RATE)), self.rms_db(tone), delta=0.2)

    def test_single_sample_clicks_go_and_a_knock_stays(self):
        audio = sine(freq=440.0, seconds=1.0, amplitude=0.3)
        for at in (5000, 12000, 20000, 31000, 40000):
            audio[0, at] = 0.95
        knock = int(0.6 * RATE)
        audio[0, knock:knock + int(0.02 * RATE)] += 0.6  # 20 ms: a sound, not a click
        cleaned, replaced = clean.declick(audio, RATE)
        self.assertGreaterEqual(replaced, 5)
        for at in (5000, 12000, 20000, 31000, 40000):
            self.assertLess(abs(cleaned[0, at]), 0.35)
        self.assertGreater(float(np.max(cleaned[0, knock:knock + int(0.02 * RATE)])), 0.85)

    def test_the_gate_lowers_the_hiss_around_a_sound_and_keeps_the_sound(self):
        rng = np.random.default_rng(1)
        hiss = (rng.standard_normal(int(2.0 * RATE)) * 0.01).astype(np.float32)[None, :]
        tone = sine(freq=700.0, seconds=0.5, amplitude=0.5)
        audio = hiss.copy()
        start = int(0.75 * RATE)
        audio[:, start:start + tone.shape[1]] += tone
        gated = clean.spectral_gate(audio, RATE)
        quiet = slice(0, int(0.5 * RATE))
        loud = slice(start + int(0.1 * RATE), start + int(0.4 * RATE))
        self.assertLess(self.rms_db(gated[:, quiet]), self.rms_db(audio[:, quiet]) - 10)
        self.assertAlmostEqual(self.rms_db(gated[:, loud]), self.rms_db(audio[:, loud]), delta=1.0)

    def test_the_modes_and_what_they_measure(self):
        rng = np.random.default_rng(2)
        audio = sine(freq=500.0, seconds=1.0, amplitude=0.4)
        audio[:, : int(0.3 * RATE)] = rng.standard_normal(int(0.3 * RATE)) * 0.005
        untouched, info = clean.clean(audio, RATE, "off")
        np.testing.assert_array_equal(untouched, audio)
        self.assertEqual(info["before_db"], info["after_db"])
        _, info = clean.clean(audio, RATE, "light")
        self.assertEqual(info["mode"], "light")
        _, info = clean.clean(audio, RATE, "full")
        self.assertLess(info["after_db"]["floor"], info["before_db"]["floor"])
        with self.assertRaises(ValueError):
            clean.clean(audio, RATE, "loud")
        self.assertEqual(generate.cleaning_mode({"category": "effect"}), "full")
        self.assertEqual(generate.cleaning_mode({"category": "ambience"}), "light")
        self.assertEqual(generate.cleaning_mode({"category": "effect", "clean": "off"}), "off")


class LabTests(unittest.TestCase):
    def test_a_series_goes_to_the_lab_without_its_failures_and_is_listed_by_sound(self):
        with tempfile.TemporaryDirectory() as folder:
            out, target = Path(folder) / "out", Path(folder) / "Lab"
            series = out / "test"
            series.mkdir(parents=True)
            clips = []
            for name, passed in (("door_shut_1", True), ("door_shut_2", False), ("wind_loop_1", True)):
                checks.write_wav(series / f"{name}.wav", sine(seconds=0.2) * 0.5, RATE)
                clips.append({"file": f"{name}.wav", "checks": {"passed": passed}})
            (series / "series.json").write_text(json.dumps({"series": "test", "clips": clips}), encoding="utf-8")
            self.assertEqual(lab.copy_series("test", out, target), 2)
            self.assertFalse((target / "test" / "door_shut_2.wav").exists())
            groups = lab.write_index(target)
            self.assertEqual([name for name, _ in groups], ["test / door_shut", "test / wind_loop"])
            text = (target / "candidates.lua").read_text(encoding="utf-8")
            self.assertIn('"Audio/Lab/test/door_shut_1.wav"', text)
            self.assertTrue(text.rstrip().endswith("}"))
            # Copying again replaces the series (a regenerated one leaves nothing stale behind).
            (series / "door_shut_1.wav").unlink()
            clips[0]["checks"]["passed"] = False
            (series / "series.json").write_text(json.dumps({"series": "test", "clips": clips}), encoding="utf-8")
            self.assertEqual(lab.copy_series("test", out, target), 1)
            self.assertEqual(sorted(p.name for p in (target / "test").iterdir()), ["wind_loop_1.wav"])
            with self.assertRaises(FileNotFoundError):
                lab.copy_series("none", out, target)


class ConfigTests(unittest.TestCase):
    def test_the_pinned_model_is_allowed_and_pinned_to_a_revision(self):
        settings = model.config()
        entry = model.check_model_allowed(settings, settings["model"]["id"])
        self.assertIn("Stability AI Community License", entry["license"])
        self.assertRegex(settings["model"]["revision"], r"^[0-9a-f]{40}$")

    def test_other_models_are_refused(self):
        with self.assertRaisesRegex(model.ModelNotAllowed, "not on the allowed list"):
            model.check_model_allowed(model.config(), "stabilityai/stable-audio-open-1.0")

    def test_medium_is_the_default_and_small_is_kept_by_name(self):
        medium = model.model_settings(None)
        self.assertEqual(medium["id"], "stabilityai/stable-audio-3-medium")
        small = model.model_settings("small-sfx")
        self.assertEqual(small["id"], "stabilityai/stable-audio-3-small-sfx")
        for settings in (medium, small):
            self.assertRegex(settings["revision"], r"^[0-9a-f]{40}$")
            self.assertEqual(model.check_model_allowed(model.config(), settings["id"])["license"],
                             "Stability AI Community License")
            self.assertIn(settings["revision"], str(model.snapshot_dir(settings)))
        with self.assertRaises(model.ModelNotAllowed):
            model.model_settings("large")

    def test_every_template_is_valid(self):
        for path in sorted((HERE / "prompts").glob("*.json")):
            template = json.loads(path.read_text(encoding="utf-8"))
            self.assertIn(template["category"], checks.CATEGORIES, path.name)
            self.assertIn("{variation}", template["prompt"], path.name)
            self.assertTrue(template["variations"], path.name)
            self.assertTrue(template["game_name"].replace("_", "").isalnum(), path.name)
            low, high = template["length"]
            self.assertLess(low, high, path.name)


class ElevenTests(unittest.TestCase):
    """eleven.py without the network or the keychain: the request it would send and the templates it reads."""

    def test_request_body_clamps_the_length_and_pins_the_model(self):
        self.assertEqual(eleven.request_body("a bolt", 0.2, 0.5)["duration_seconds"], 0.5)
        self.assertEqual(eleven.request_body("a bolt", 45, 0.5)["duration_seconds"], 30.0)
        body = eleven.request_body("a bolt", 1.2, 0.4)
        self.assertEqual(body, {"text": "a bolt", "duration_seconds": 1.2, "prompt_influence": 0.4,
                                "model_id": "eleven_text_to_sound_v3"})

    def test_prompt_prefers_the_template_s_own(self):
        template = {"prompt": "a door, {variation}.", "variations": ["slammed", "softly"]}
        self.assertEqual(eleven.prompt_for(template, 1), ("a door, softly.", "softly"))
        template["eleven_prompt"] = "A door slammed."
        self.assertEqual(eleven.prompt_for(template, 0)[0], "A door slammed.")

    def test_elevenlabs_is_allowed_and_its_licence_says_non_commercial(self):
        settings = eleven.settings()
        self.assertIn(settings["id"], [entry["id"] for entry in model.config()["allowed_models"]])
        self.assertIn("non-commercial", settings["license"])

    def test_eleven_prompts_describe_the_sound_only(self):
        for path in sorted((HERE / "prompts").glob("*.json")):
            template = json.loads(path.read_text(encoding="utf-8"))
            if "eleven_prompt" in template:
                self.assertIn("no music", template["eleven_prompt"], path.name)
                self.assertGreater(template.get("eleven_seconds", 1.0), 0, path.name)


if __name__ == "__main__":
    unittest.main()
