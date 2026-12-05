# Asset library

One local page with every asset of the project: textures, props, sounds and models, each with a preview, where it
lives, where it is used, and the owner's decision on it. The owner decides there; agents read the same decisions
when they build levels (`.claude/skills/penumbra-asset-library`).

```sh
python3 Tools/AssetLibrary/library.py serve                     # http://127.0.0.1:8770 (local only)
python3 Tools/AssetLibrary/library.py list --kind prop --status accepted --search wood
python3 Tools/AssetLibrary/library.py list --json               # everything, for an agent
```

Python's standard library only: nothing to install, on the Mac and on Windows.

## What it lists

| Kind | Found in | Preview | Default status |
|---|---|---|---|
| texture | `docs/art/textures/catalog/<material>/*.json` (AssetGen's catalog) | the catalog's 2x2 preview | accepted when it is in `Assets/Textures`, else candidate |
| prop | `Assets/Models/Props/<family>/*.json` (PropGen) | an engine thumbnail, `docs/art/props/thumbs` | candidate |
| sound | `Assets/Audio/Generated/*.json` (AudioGen, the owner accepted them), `Assets/Audio/*.wav` (procedural placeholders) | a player | accepted / candidate |
| sound candidate | `Tools/AudioGen/out/<series>/series.json` (local only) | a player | the listening room's verdict |
| model | `Assets/Models/Characters/*.glb` | the gallery's front pictures of the cast made from the file (below) | accepted |
| character | `docs/art/characters/cast.json` (`CAST` in `BuildDemoProject.py`: the people of the levels) | engine pictures from four sides (front, 3/4, side, back), `docs/art/characters/turnarounds` | candidate |

A character's card shows its role, file, face, what it carries, where it comes from, the levels it stands in and its
own attributes (free-form, added in `CAST`).

Nothing is copied: the library reads what the tools leave. "Used in" comes from every scene, prefab and script that
names the asset's path.

## Decisions

Four statuses: **candidate** (not judged yet), **accepted** (for the game), **change** (with a note: what to do,
links welcome), **archived** (kept, not for now). A decision overrides the default and lives in
`docs/assets/decisions.json`:

```json
{"assets": {"prop:crate_small": {"status": "accepted", "note": "the kitchen yard", "date": "2026-11-28T12:00:00"}}}
```

The file is in the repository, so the owner's planning project and every agent see the same decisions. A sound
candidate's decision is also written to its series' `feedback.json`, so `Tools/AudioGen/promote.py` carries it out
as before (accepted → accept, change → change, archived → reject); the listening room (`review.py`) stays for
listening to one series in order.

## For agents

* Before using an asset in a level, prefer `accepted`; never use `archived`; a `change` is work to do first (its
  note says what).
* `library.py set <id> <status> --note ...` records a decision; only on the owner's word.
* New assets appear by themselves once their tool writes them; props need a thumbnail: run
  `python3 Tools/PropGen/thumbnails.py`, then `PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl
  --project DemoProject` (a new prop needs its place in the prop lab first).
* Characters' pictures: after a change to a character (its file, look, face or a new cast member), run
  `python3 Tools/BuildDemoProject.py`, then `PenumbraEditor --headless --exec docs/art/characters/Turnarounds.jsonl
  --project DemoProject` (the studio, `Scenes/CharacterStudio.pscene`: a dark backdrop, three lights, no player).

## The page's server

`server.py` listens on 127.0.0.1 only. It serves the page, the list (`/api/assets`), previews (`/file`: only PNG,
JPEG and WAV files under `docs/art`, `Assets/Textures`, `Assets/Audio` and `Tools/AudioGen/out`) and takes
decisions (`POST /api/decision`). Previews are revalidated by their modification time (the browser keeps them and
gets a 304 until a file changes) and sounds come in byte ranges (seeking; Safari plays nothing without them). The page
builds its cards once: filters and the search only hide and show them, off-screen cards are not drawn, and a sound's
player is made when its ▶ is clicked (one sound plays at a time). A
decision changes only its own card at once and is saved in the background; a refused one puts the card back with
the reason. After an update of `server.py`, restart `serve`.

## Tests

`Tools.AssetLibrary` (CTest, any Python 3): every kind is found with unique ids, props have thumbnails, textures'
defaults, where assets are used, sound candidates carry the listening room's verdicts, queries, decisions (saved,
validated, overriding), a sound candidate's decision reaching its `feedback.json`, and the server (lists, takes
decisions, refuses anything outside the previews, answers 304 and byte ranges).
