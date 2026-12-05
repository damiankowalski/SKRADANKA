---
name: penumbra-asset-library
description: Find, review and choose the project's assets (textures, props, sounds, models) and the owner's decisions on them through the asset library (Tools/AssetLibrary). Use before dressing a level or a scene with assets, when the owner asks what assets exist or wants to review them, or to act on the owner's decisions (accepted, change, archived).
---

# The asset library

Read `Tools/AssetLibrary/README.md` first.

## When

* Choosing assets for a level, a room or a scene: start from what the owner accepted.
* The owner wants to look at assets and decide: start the page for them (`library.py serve`).
* Acting on decisions: every `change` has a note (often with links); every `archived` asset stays out of levels.

## How

```sh
python3 Tools/AssetLibrary/library.py list --status accepted --kind prop --search kitchen
python3 Tools/AssetLibrary/library.py list --status change            # work waiting
python3 Tools/AssetLibrary/library.py serve                            # the owner's page, 127.0.0.1:8770
```

1. Prefer `accepted`; a `candidate` may be used in a test scene and shown to the owner; never `archived`.
2. A `change` goes back to its tool: AssetGen (textures), PropGen (props: the family script), AudioGen (sounds: a
   new series; `promote.py` reads the sound candidates' decisions). Links in a note are references to read for
   wording and intent; never copy licensed content.
3. Record a decision (`library.py set`) only when the owner gave it in the conversation.
4. After new props, render their thumbnails (`Tools/PropGen/thumbnails.py`, then the `.jsonl` in the editor);
   after a character changes, its four pictures (`BuildDemoProject.py`, then `docs/art/characters/Turnarounds.jsonl`).
