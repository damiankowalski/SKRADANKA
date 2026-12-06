# ArtStudio ("Pracownia"): pictures for the game

A local page on the owner's Mac for making pictures that do not tile: paintings and portraits for walls, tapestries,
signs, sheets of paper for readables, concept art of places, loading screens, item icons. The owner works in it by
hand; agents use the same studio from the command line (`.claude/skills/penumbra-generate-picture`), so every
picture lands in one gallery and can be edited further by either. Tileable materials stay in `Tools/AssetGen`.

```sh
Tools/ArtStudio/start.command            # double-click in Finder: the page at http://127.0.0.1:8770
```

The window that opens runs the server; closing it (or Ctrl+C) stops it. If the studio already runs, the script
only opens the page. The page talks to `127.0.0.1` only.

## The way of working (the page is in Polish)

1. **A new series**: pick a kind (its size and a style sentence matching `docs/art/World.md`, which can be switched
   off), describe the picture in Polish. It is translated into English in a field you can correct: the English is what
   the model gets. Up to 8 variants, a seed (empty: random; variants take seed, seed+1, ...).
2. **Choose**: ⭐ adds to favourites; a picture can be put aside "Do poprawki" (to fix later) or rejected (hidden,
   never deleted). Filters: all, favourites, to fix, final, rejected, a kind, only the newest version of each work.
3. **Edit a chosen picture** instead of starting again: write what to change ("dodaj kota na stole", "zrób noc za
   oknem"). FLUX.2 klein's edit mode changes that and keeps the rest (`edit_suffix` in `config.json` asks it to).
   Every edit is a new version; a picture's versions are a tree shown under it, and any of them can be edited again.
4. **Similar variants**: Z-Image from the picture itself (image to image), the same composition with other details;
   "similarity" 0.1-0.9 says how close.
5. **A new series with this description and seed**: fills the form to start again from a picture with a changed
   description.
6. **Save as final**: copies the picture into the game as `DemoProject/Assets/Textures/Pictures/<name>.png` with
   `<name>.json` beside it: every step that made it (model, revision, licence, prompts in both languages, seed,
   steps, size). Such files are committed like any asset; the rest of the gallery never enters git.

## Models

Both already on the Mac for AssetGen and the owner's other tools; the studio never downloads anything and runs mflux
offline (`HF_HUB_OFFLINE=1`).

| Model | Licence | Used for | Speed on the M1 Pro (16 GB) |
|---|---|---|---|
| Z-Image Turbo (`Tongyi-MAI/Z-Image-Turbo`, pinned revision), 8-bit | Apache-2.0 | new series, similar variants | 1-3 min per picture with the game's editor open, faster without |
| FLUX.2 klein 4B (pinned revision), 8-bit | Apache-2.0 | edits of a picture | about 2 min per edit at 832x1088 |

Z-Image loads from `~/AI/models/z-image-turbo-q8` (the owner's `mflux-save` copy, 11 GB instead of 33 GB) when its
`mflux_model.json` names the pinned revision and 8 bits; otherwise from the Hugging Face cache, quantized on load.
Peak memory is about 12 GB: close the editor for long series. mflux comes from AssetGen's environment
(`Tools/AssetGen/.venv`, `mflux_bin` in `config.json`): without it the gallery works and generation says what is
missing.

## Files

| What | Where | In git |
|---|---|---|
| The tool: `studio.py`, `artstudio/` (store, runner, queue, server, `page.html`), `config.json`, tests | `Tools/ArtStudio/` | yes |
| The gallery: `images/<id>.png` + `<id>.json`, `prompts.jsonl` | `~/AI/pracownia` (`ARTSTUDIO_HOME`) | never |
| Final pictures + provenance | `DemoProject/Assets/Textures/Pictures/` | yes |

A picture's record holds its kind, operation (`generate`, `edit`, `variation`), model, prompts (Polish, English, and
the full prompt sent), seed, steps, size, `parent` and `root` (the versions' tree), favourite, status (`later`,
`final`, `rejected`) and note.

## Rules

* One model at a time: the page's queue runs one job, and every run (page or command line) holds a lock file in the
  data home, so a command-line run waits for the page's job.
* Only the models in `config.json`, at their pinned revisions; another model is a deliberate change in its own PR,
  with the owner's approval of the download.
* Translation goes online (Google Translate's public endpoint, the owner's choice, 2026-12-06): only the Polish
  description leaves the Mac. Without a network, type the English.
* Prompts never name games, films, studios or living artists.
* Nothing is deleted: rejected pictures only get a status.

## Command line (agents)

```sh
P=Tools/AssetGen/.venv/bin/python
$P Tools/ArtStudio/studio.py kinds
$P Tools/ArtStudio/studio.py generate --kind portrait --pl "portret starego burmistrza" --variants 4
$P Tools/ArtStudio/studio.py edit <id> --pl "zmień płaszcz na zielony" --variants 2
$P Tools/ArtStudio/studio.py variation <id> --strength 0.5 --variants 4
$P Tools/ArtStudio/studio.py list --favourites
$P Tools/ArtStudio/studio.py final <id> portret_burmistrza
```

Each run prints the new pictures' ids and files (read them to look at them). `--en` gives the English directly.

## Tests

`python3 -m unittest discover -s Tools/ArtStudio/tests` (CTest `Tools.ArtStudio`): the store and its versions, the
final copy with provenance, requests turned into mflux commands, a fake mflux run through the queue (cancelling a
waiting job), the translation's parsing and the page's API. Standard library only, no model; the fake-mflux tests are
skipped on Windows.

## Later

Masks (repaint only a marked area), upscaling chosen pictures (SeedVR2), background removal for icons (BiRefNet), the
final pictures in the asset library: each needs the owner's approval (and of any download).
