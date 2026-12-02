# The character lab

`Scenes/CharacterLab.pscene` stands every character side by side to judge their looks and clips in the game's light,
with the thief among them to walk, sneak, run and jump. Built by `Tools/BuildDemoProject.py` (`build_character_lab`),
run by `Scripts/Lab/CharacterLab.lua`. The characters themselves: `DemoProject/Assets/Models/Characters/README.md`.

```sh
build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/CharacterLab.pscene     # macOS
build\release\bin\PenumbraRuntime.exe --project DemoProject --scene Scenes/CharacterLab.pscene  # Windows
```

## What is there

| Part | What you test |
|---|---|
| **The figures** | The thief, a watchman, the sergeant and the cook (servants and townsfolk wear the same), 2.5 m apart under a lamp each, facing the start. |
| **The thief** | Walk (W, A, S, D: 1.6 m/s), run (Shift: 3 m/s, the jog with a shorter stride), sprint (Alt + Shift: 5 m/s, the jog), sneak (C), jump (Space): his clips and how fast his feet go. |
| **The panel** | Tab: the mouse is free and the thief stands still. **Clips**: any clip on every figure, looping or once, at x0.25 to x2. **Light**: the lamps, the moon only (night, as a guard sees them) or bright. **Turn**: facing you, a side, the back, or spinning. **Hands**: stand-in props hung on the figures' bones (`BoneAttachment`, `anim.attach`): a club in the right hand, a lantern with its light in the left, a scabbard at the hip, a cap on the head; they follow every clip until the real props replace them. |

Top left: the clip, how it plays, the speed and the light.

## Adding to it

* **A character**: a line in `CHARACTER_LAB_FIGURES` (`Tools/BuildDemoProject.py`).
* **A clip** appears by itself: the panel lists `Scripts/AI/Clips.lua`, which `Tools/ImportCharacters.py` writes.

## Tests

`DemoProject/Drives/CharacterLab.jsonl` drives the lab as the owner plays it (the thief walks, jogs and sneaks, Tab,
a clip, a speed, the moon, a turn, the stand-in props on a walk, the death from the side), windowed before a hand-over and headless in CTest
(`Scene.CharacterLabDrive`). `CharacterLab: every clip plays on every character...` (LevelTests): every clip of
`Clips.lua` is in both models and plays on every figure, the parts characters hide exist, each is 1.7-2.0 m tall.
