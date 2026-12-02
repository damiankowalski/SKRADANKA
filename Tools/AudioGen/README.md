# AudioGen: local sound effects and ambience

Generates sound effects (footsteps, doors) and ambience loops (night wind) on an Apple Silicon Mac with
**Stable Audio 3 Medium** (Stability AI, 2B parameters, Stability AI Community License; Small SFX, 0.6B, kept for
quick drafts) through the `stable-audio-3` library (MIT) on PyTorch. One command loads the model, generates a series,
cleans and checks it and exits.
The agent cannot hear: objective checks reject broken clips, and the owner judges the rest in a listening room.
Agents: `.claude/skills/penumbra-generate-audio`. The brief: `docs/research/AudioGenBrief.md`.

## What lives where

| What | Where | Size | In git |
|---|---|---|---|
| The tool: `generate.py`, `review.py`, `promote.py`, `audiogen/`, `prompts/`, `config.json`, `setup.sh`, tests | `Tools/AudioGen/` | small | yes |
| Pinned dependencies | `pyproject.toml`, `uv.lock` | small | yes |
| Python environment (Python 3.12 from uv, stable-audio-3 at a pinned commit, PyTorch 2.7.1) | `Tools/AudioGen/.venv` | ~0.6 GB | no (ignored) |
| Series: finished clips, raw model output, provenance, the owner's feedback | `Tools/AudioGen/out/<series>/` | ~1 MB per effect, ~20 MB per 60 s loop | no (ignored) |
| Accepted sounds and their provenance | `DemoProject/Assets/Audio/Generated/` | 16-bit WAV | yes |
| Model weights, pinned revisions | `$HF_HOME/hub` (default `~/AI/huggingface`) | Medium 10.4 GB, Small 3.5 GB | never |
| Hugging Face token | `$HF_HOME/token` | - | never |

`HF_HOME` is shared with AssetGen and other tools. The model is gated: the Hugging Face account behind the token
must have accepted its terms on huggingface.co.

## The models

**Medium** (`stabilityai/stable-audio-3-medium`, 2B parameters, effects and music, revision `d4d3579`, 10.4 GB,
downloaded with the owner's approval) is the default since 2026-11-30: the owner compared it with Small on the same
templates and seeds and found it better. **Small SFX** stays as `--model small-sfx` (`config.json` `models`) for quick
drafts. Both have the same licence and gate. The library warns that Medium is not meant for the CPU; it runs there
(`torch.compile` falls back with warnings): on the M1 Pro it loads in 46 s, makes a door shut in 14-27 s, a 5 s creak
in 22-30 s and a 60 s loop in 80-87 s (four to seven times Small), at 9 GB of memory: close other apps. The comparison
rendered the same templates and seeds with both into two series:

```sh
.venv/bin/python generate.py door_shut door_creak wind_loop --variants 3 --seed 6000 --series compare_small --model small-sfx
.venv/bin/python generate.py door_shut door_creak wind_loop --variants 3 --seed 6000 --series compare_medium
```

`setup.sh` checks and downloads the default model only. Removing Small (the owner's call):
`rm -rf "$HF_HOME/hub/models--stabilityai--stable-audio-3-small-sfx"`.

## Cleaning

The owner hears hiss, crackles and rumble in the model's output, so every clip is cleaned before it is finished
(`audiogen/clean.py`; the `_raw.wav` stays as the model made it):

| Step | Effects (`full`) | Ambience (`light`) |
|---|---|---|
| High-pass at 30 Hz (rumble) | yes | yes |
| De-click: single-sample spikes replaced by the local median (a run over 2 ms is the sound, never touched) | yes | yes |
| Spectral gate: the hiss per frequency, measured in the clip's quietest fifth, taken out by at most 18 dB where the sound does not rise above it | yes | no: wind and rain are themselves a noise |

A template may set `"clean": "full"`, `"light"` or `"off"`. Each clip's provenance records `cleaning`: the hiss under
the sound and the sound's own body, in dBFS, before and after. On the comparison series the gate took 6-21 dB of
hiss off the creaks and 2-5 dB off the door shuts, the body 1-3.5 dB. An A/B of a series before and after (no model):

```sh
.venv/bin/python generate.py --reprocess --series compare_medium --into compare_medium_clean
python3 lab.py compare_medium compare_medium_clean      # both in the audio lab's Candidates tab
```

## Licence

The Stability AI Community License: the generated sounds are the owner's; commercial use is free up to USD 1M
revenue a year, above that an enterprise licence is needed (stability.ai/license). Its text encoder (T5Gemma) comes
with the Gemma Terms of Use. Every promoted sound carries the model, revision and licence in its provenance file.

## Setup

```sh
Tools/AudioGen/setup.sh check        # changes nothing: Apple Silicon, uv, .venv, token, model, disk, the editor
Tools/AudioGen/setup.sh install      # .venv from uv.lock (asks first)
Tools/AudioGen/setup.sh login        # hf auth login into HF_HOME; skipped if a token is there
Tools/AudioGen/setup.sh download     # the pinned revision into HF_HOME; skipped if it is there (asks first)
```

On Windows or Linux `setup.sh` says that generation needs Apple Silicon and exits with 1; the tests still run.
Close `PenumbraEditor` before generating on a 16 GB Mac.

## The cycle

1. **Generate** a series: 3-4 variants per sound, each a different seed and a different line of the template's
   `variations`.

   ```sh
   cd Tools/AudioGen
   .venv/bin/python generate.py footstep_stone footstep_wood door_creak wind_loop --variants 4 --series first
   .venv/bin/python generate.py door_creak --variants 3 --seed 2000 --series second   # new seeds
   ```

   Per variant `out/<series>/` gets `<sound>_<seed>.wav` (as the game plays it), `<sound>_<seed>_raw.wav` (the
   model's own output) and `<sound>_<seed>.json` (provenance and the checks), plus `series.json`. A variant that
   fails a check is marked REJECTED and the run exits with 1; it stays in the series so the owner can hear why.
   After a change to the processing, `generate.py --reprocess --series first` redoes the finished clips and the
   checks from the raw files without the model.

2. **Listen**: `.venv/bin/python review.py first` opens `http://127.0.0.1:8765` (local only). Per clip: the
   finished clip and the raw one, the waveform (click to play from there), prompt, seed, the checks; ✓ accept,
   ✗ reject or ↻ change with a note (a change needs one). Every click saves `out/<series>/feedback.json`:

   ```json
   {"series": "first", "updated": "2026-11-28T08:10:00",
    "clips": {"door_creak_1001": {"decision": "change", "note": "slower, less squeak", "date": "..."}}}
   ```

   Without a browser: the files in Finder, and `feedback.json` written by hand in the same shape.

3. **Carry out** the verdicts: `.venv/bin/python promote.py first --dry-run`, then without `--dry-run`.
   * accept: the finished clip goes to `DemoProject/Assets/Audio/Generated/<game name>_<NN>.wav` with
     `<same>.json` (prompt, seed, steps, model + revision, licence, date, `ai_generated`, the checks, the source
     series and the owner's decision and note). Promoting twice copies nothing twice. A clip that failed the
     checks is never promoted.
   * change: `out/<series>/changes.json` lists the clip, its prompt and the note. The agent rewrites the template's
     prompt or variations along the note and generates a new series.
   * reject: nothing.
   * accept under another name: `--accept-as footstep_soft_1001=Footstep_Gravel` when the owner's note puts a
     clip to another use ("this sounds like gravel"); its provenance says "accepted as Footstep_Gravel".

4. **Use** the sounds: scenes and scripts reference `Audio/Generated/...` (the listening scene first,
   `Scenes/AudioLab.pscene`, docs/AudioLab.md), and the commit carries the WAV and its provenance.

   Before a verdict, `python3 lab.py <series>` copies a series into the audio lab (git-ignored), where the
   Candidates tab plays each clip in the game, at a distance and side you choose.

## ElevenLabs (eleven.py)

For sounds the local model does badly (the owner, 2026-12-02: the crossbow's shots and the bolts' impacts), one clip
per template comes from ElevenLabs' sound effects API (`eleven_text_to_sound_v3`) on the owner's account, through the
same cleaning, checks, listening room and `promote.py`:

```sh
.venv/bin/python eleven.py crossbow_shot impact_wood --series bolts            # one clip each: <sound>_e0
.venv/bin/python eleven.py impact_moss --series moss --take 1                    # another try at one sound
```

* **The key** lives in the macOS keychain, put there by the owner (`security add-generic-password -a "$USER" -s
  elevenlabs-api-key -w`); `eleven.py` reads it for the request and never prints or writes it. The owner's key may
  only make sound effects (no `user_read`), so the credits left are seen on elevenlabs.io, not here.
* **Cost**: 40 credits a second of sound (the Free plan has 10,000 a month): a 1.2 s impact is about 50. One clip per
  template; a "change" is one new take, not a series.
* **The clip** comes as MP3 (WAV at 44.1 kHz needs the Pro plan) and is decoded with macOS's `afconvert`; a template's
  `eleven_prompt` (short and plain, one sound) and `eleven_seconds` are used when it has them.
* **Licence**: on the Free plan the output is the owner's but for non-commercial use only (ElevenLabs' terms, 1c).
  These sounds are the prototype's: before release they need a paid plan's licence or a replacement. Each clip's
  provenance says so (`license`, `commercial_use: false`).

## Templates

A sound is `prompts/<sound>.json`: `category` (`effect` or `ambience`), `prompt` with `{variation}`, `variations`
(one per variant), `generate_seconds` (what the model is asked for), `length` (the finished clip's allowed range),
`game_name` (the asset's name), for `eleven.py` `eleven_prompt` and `eleven_seconds`, and for effects `mono` and `first_event` (keep only the first sound of a clip:
one footstep out of the few the model makes), for ambience `loop`. An impulsive
loop (a crackling fire, whose pops meet the peak ceiling first) sets `limiter` (a look-ahead peak limiter lets its
body reach the loudness) or its own `lufs_range`. `feedback` records what the owner's notes changed in the prompt. Describe sounds plainly (material, place,
distance, "no music, no voices"); never name games, films, studios or living people.

## Checks

The finished clip must pass, per category (`audiogen/checks.py`):

| | effect (3D, `audio.play_at`) | ambience (2D loop) |
|---|---|---|
| Channels | mono | stereo |
| Level | peak-normalised to -3 dBTP; loudness -36 to -12 LUFS | -30 LUFS (-33 to -27) |
| True peak (4x oversampled) | ≤ -1 dBTP | ≤ -3 dBTP |
| Silence before the sound | ≤ 0.05 s (trimmed, 3 ms fade in, 20 ms fade out) | ≤ 0.5 s |
| Loop | - | 2 s equal-power crossfade; the seam's jump ≤ 6 dB over the clip's own motion |

Always: no clipped samples, not silent (peak above -55 dBFS), the template's length range, 16-bit PCM WAV at
44.1 kHz (the engine plays any rate; the old procedural sounds are 22.05 kHz). Loudness is ITU-R BS.1770-4
(K-weighting, 400 ms blocks, absolute and relative gates); clips shorter than one block are measured ungated.
Effects are levelled by their peak because integrated loudness says little about a 0.1 s step; the game's
`AudioSource.Volume` and `audio.play_at` volume set the mix.

## Measurements (M1 Pro, 16 GB, CPU)

| | |
|---|---|
| Loading the model | 11.5 s |
| A 10 s clip, 8 steps | 3.9 s |
| A 60 s clip, 8 steps | 8.8 s |
| Peak memory | 4.5 GB |

The model runs on the CPU (`Generator(device="cpu")`); a series of 16 clips takes a couple of minutes.

## Tests

`Tools/Test.sh` / `Tools\Test.bat` run `Tools.AudioGen` (CTest) when `uv` is installed: BS.1770 loudness (a full
scale 997 Hz sine is -3.01 LUFS), true peak between samples, every rejection (silent, clipped, stereo effect,
leading silence, length, loop seam), broken and missing files, the first-event cut, the listening room's server
(saves verdicts, serves nothing outside the series), promotion (accept, change, reject, refused, twice) and the
model allow-list. numpy and scipy only, no model (CI runs them on Windows and macOS). By hand:
`uv run --project Tools/AudioGen --frozen python -m unittest discover -s Tools/AudioGen/tests`.

## Updating

Only deliberately, in a PR of its own: the library's commit in `pyproject.toml` and `config.json`, `uv lock`,
`setup.sh install`, rerun a series and compare. `audiogen/model.py` loads the pinned snapshot itself (the
library's own `from_pretrained` fetches the latest revision) and points the text encoder at the same snapshot with
the Hub offline, so a new library version can break it. A new model revision: change `revision`, `setup.sh
download`, compare. A new model: add it to `allowed_models` with its licence; non-commercial models never.

## Removing everything

```sh
Tools/AudioGen/setup.sh uninstall --dry-run            # lists everything with sizes, removes nothing
Tools/AudioGen/setup.sh uninstall                      # .venv and out/ only (asks first)
Tools/AudioGen/setup.sh uninstall --with-model         # also the model in HF_HOME (shared: other tools lose it)
```

uv's cache and Python 3.12 are shared with AssetGen: `Tools/AssetGen/setup.sh uninstall --with-uv-cache`. The token
is never removed by the script (Tools/AssetGen/README.md, "Removing everything").

## The first cycle (2026-11-28)

The owner listened to the series `first` and `second` (37 clips) and accepted 10: a stone footstep, three door
shuts, four rain loops, a fire loop (after the limiter) and two soft steps reclassified as gravel. They are in
`Assets/Audio/Generated` and play in the game (`Scripts/AI/Noises.lua`: stone and gravel steps, doors falling shut;
the rain in the levels) and in the listening scene (now the audio lab, `Scenes/AudioLab.pscene`). The notes
(door creaks too artificial, footsteps too thin, a more wailing wind, a cleaner fire, boots on metal) rewrote the
templates. Of the series `third` (24 clips) the owner accepted 16 more: five stone, four wooden and three metal
footsteps, four fire loops, and a door creak reclassified as an iron bolt (now the lock's sound); the wind goes round once more. The door creak, rewritten after two reference sounds the owner linked
(series `fourth`, 2026-11-30): two of four accepted, now the doors' opening sound (`Door_01`, `Door_02`). The reference pages linked in the notes
were read for their wording only (their sounds are licensed and cannot be heard by the agent).

## Reference libraries

Commercial libraries the owner likes the sound of, read for their vocabulary only: the agent cannot hear them,
their sounds are licensed and never enter a prompt, the model or the repository.

| Library | What we take from it |
|---|---|
| Epidemic Sound (epidemicsound.com, the owner's pick, 2026-11-30) | Its sound-effect categories as a checklist and their words in prompts: doors (antique, creak, dungeon, gate, prison, stone, wood, knock), fire (burning, crackle, torch), ambience (historical, rural, underground, room tone), footsteps (human, horse), wind and rain. Using its sounds in the game itself would need a plan that covers games (not confirmed from its pages; ask Epidemic Sound) and is the owner's decision. |
