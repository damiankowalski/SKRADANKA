#!/usr/bin/env python3
"""One sound per template from ElevenLabs' sound effects API, into an AudioGen series (Tools/AudioGen/README.md).

    .venv/bin/python eleven.py shot_water shot_fire crossbow_reload --series crossbow_eleven
    .venv/bin/python eleven.py shot_gas --series crossbow_eleven --take 2          # another try at one sound

For sounds the local model does badly (the owner, 2026-12-02). Each call costs credits (40 a second of sound on the
owner's Free plan, 10,000 a month), so it makes one clip per template unless asked for another `--take`. The clip goes
through the same cleaning and checks as generate.py, the listening room plays it and promote.py moves an accepted one
into the game. The licence: the Free plan allows non-commercial use only (ElevenLabs' terms, 1c), so these sounds are
for the prototype and need a paid plan's licence, or a replacement, before the game is released; each clip's
provenance says so.

The API key lives in the macOS keychain (`security add-generic-password -a "$USER" -s elevenlabs-api-key -w`): it is
read for the request and never printed, logged or written anywhere. Prompts describe the sound only.
"""

import argparse
import json
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import generate  # noqa: E402
from audiogen import checks  # noqa: E402
from audiogen.model import config  # noqa: E402

ENDPOINT = "https://api.elevenlabs.io/v1/sound-generation"
OUTPUT_FORMAT = "mp3_44100_128"  # WAV at 44.1 kHz needs the Pro plan; the MP3 is decoded with macOS's afconvert
KEYCHAIN_SERVICE = "elevenlabs-api-key"
CREDITS_PER_SECOND = 40


def settings():
    """config.json's "elevenlabs": {id, model_id, license}."""
    return config()["elevenlabs"]


def api_key():
    """The key from the keychain, or exit with how to add it."""
    result = subprocess.run(["security", "find-generic-password", "-s", KEYCHAIN_SERVICE, "-w"], capture_output=True,
                            text=True)
    key = result.stdout.strip()
    if result.returncode != 0 or not key:
        sys.exit(f"no ElevenLabs key in the keychain: security add-generic-password -a \"$USER\" -s {KEYCHAIN_SERVICE} -w")
    return key


def prompt_for(template, take):
    """The template's own ElevenLabs prompt ("eleven_prompt", short and plain) if it has one, else its prompt with the
    take's variation."""
    variations = template.get("variations") or [""]
    variation = variations[take % len(variations)]
    text = template.get("eleven_prompt") or template["prompt"].replace("{variation}", variation).strip()
    return text, variation


def request_body(text, seconds, prompt_influence):
    return {
        "text": text,
        "duration_seconds": round(min(max(seconds, 0.5), 30.0), 2),
        "prompt_influence": prompt_influence,
        "model_id": settings()["model_id"],
    }


def fetch(body, key):
    request = urllib.request.Request(f"{ENDPOINT}?output_format={OUTPUT_FORMAT}", data=json.dumps(body).encode("utf-8"),
                                     headers={"xi-api-key": key, "Content-Type": "application/json"}, method="POST")
    try:
        with urllib.request.urlopen(request, timeout=120) as response:
            return response.read()
    except urllib.error.HTTPError as error:
        detail = error.read().decode("utf-8", "replace")[:400]
        sys.exit(f"ElevenLabs refused the request ({error.code}): {detail}")


def decode(mp3_bytes, wav_path):
    """MP3 to 16-bit WAV at its own rate, with macOS's afconvert (no install)."""
    with tempfile.TemporaryDirectory() as tmp:
        mp3 = Path(tmp) / "clip.mp3"
        mp3.write_bytes(mp3_bytes)
        subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16", str(mp3), str(wav_path)], check=True)


def run(args):
    series = generate.OUT / args.series
    series.mkdir(parents=True, exist_ok=True)
    model = settings()
    key = api_key()
    spent = 0
    failed = 0
    for sound in args.sounds:
        template = generate.load_template(sound)
        text, variation = prompt_for(template, args.take)
        seconds = args.seconds or template.get("eleven_seconds") or template["generate_seconds"]
        body = request_body(text, seconds, args.prompt_influence)
        t0 = time.time()
        mp3 = fetch(body, key)
        taken = time.time() - t0
        spent += body["duration_seconds"] * CREDITS_PER_SECOND
        stem = f"{sound}_e{args.take}"
        wav = series / f"{stem}.wav"
        raw_path = series / f"{stem}_raw.wav"
        decode(mp3, raw_path)
        raw, rate = checks.read_wav(raw_path)
        cleaning = {}
        audio = generate.finish(raw, rate, template, cleaning)
        checks.write_wav(wav, audio, rate)
        measures, failures = checks.check(audio, rate, template["category"], template.get("length"), template.get("loop", False),
                                          template.get("lufs_range"))
        data = generate.record(template, sound, 0, variation, text, {"steps": None, "cfg_scale": None}, rate, wav, measures,
                               failures, taken, {"id": model["id"], "revision": model["model_id"], "license": model["license"]})
        data.update({"seed": None, "take": args.take, "library": "ElevenLabs API (" + ENDPOINT + ")",
                     "generated_seconds": body["duration_seconds"], "prompt_influence": body["prompt_influence"],
                     "commercial_use": False, "cleaning": cleaning})
        wav.with_suffix(".json").write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        failed += bool(failures)
        verdict = ("ok" if not failures else "REJECTED: " + "; ".join(failures)) + f" ({generate.describe(cleaning)})"
        print(f"{stem}: {taken:.1f} s, {measures['seconds']} s long, {measures['lufs']} LUFS, "
              f"{measures['true_peak_dbtp']} dBTP: {verdict}", flush=True)
    generate.write_index(series)
    print(f"About {spent:.0f} credits spent. Series: {series}  (listen: .venv/bin/python review.py {args.series})")
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sounds", nargs="+", help="templates in prompts/ (without .json)")
    parser.add_argument("--series", required=True, help="the series folder in out/")
    parser.add_argument("--take", type=int, default=0, help="which try (another variation, another file name)")
    parser.add_argument("--seconds", type=float, help="length to ask for (default: the template's)")
    parser.add_argument("--prompt-influence", type=float, default=0.5, help="0-1: how literally the prompt is followed")
    return run(parser.parse_args())


if __name__ == "__main__":
    sys.exit(main())
