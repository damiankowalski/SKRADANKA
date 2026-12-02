# The audio lab

`Scenes/AudioLab.pscene` plays every sound the game has where and when the game plays it: to judge sounds in play
rather than in a list, and to check that a sound is in sync with what the picture does. It replaced the listening
scene. Built by `Tools/BuildDemoProject.py` (`build_audio_lab`), run by `Scripts/Lab/AudioLab.lua`.

```sh
build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/AudioLab.pscene     # macOS
build\release\bin\PenumbraRuntime.exe --project DemoProject --scene Scenes/AudioLab.pscene  # Windows
```

## What is there

| Station | What you test |
|---|---|
| **The floors** | A strip of every floor (stone, wood, a metal grate, gravel, carpet, grass, moss), 4 m each, labelled. Walk, sneak (C), run (Shift), sprint (Alt + Shift), jump (Space). |
| **The ledge** | 1.4 m high along the strip's east side, up a ramp from the south: drop onto any floor to hear its landing. |
| **The wall of doors** | West of the strip. Each door plays one variant of the creak and the thud (its label names them); one plays them as the game does (at random); one plays the old procedural sounds; one is locked (picking, the bolt). F works a door. |
| **The far doors** | 3, 10 and 25 m east of the strip's end: the same door heard from further away, one at a time or in a cycle (the panel's Doors tab). |
| **The hearth** | South-west of the start: the fire loop in 3D. |
| **The panel** | Tab: the mouse is free and the thief stands still. **Ambience**: any accepted loop (wind, rain, fire), silence, its volume, the hearth on or off. **Effects**: any accepted clip and the old procedural ones, played at the ears or 2, 8 or 20 m ahead, left, right or behind where you look (a marker shows where). **Candidates**: AudioGen series not yet judged (below). **Doors**: the far doors and the wall of doors from a distance. |

Top left: the floor underfoot, the last sound played (which variant), the ambience.

## Candidates

`python3 Tools/AudioGen/lab.py <series> [<series> ...]` copies a series' clips that passed the checks into
`Assets/Audio/Lab/<series>/` and lists them in `Assets/Audio/Lab/candidates.lua`; load the scene again and they are in
the Candidates tab. The folder is git-ignored: candidates enter the repository only through `promote.py`, after the
owner's verdict in the asset library. `lab.py --clear` empties it.

## Adding to it

* **A new accepted sound** appears by itself: `Tools/BuildDemoProject.py` writes `Scripts/Lab/AudioCatalog.lua` from
  `Assets/Audio/Generated` (effects and loops apart, by game name), and new door variants get doors of their own.
* **A floor**: a surface in `SURFACES` and a name in `AUDIO_LAB_FLOORS`.
* **A station** (a well, a bell, a guard's patrol to hear footsteps from afar): entities in `build_audio_lab`, and
  its controls as a tab: an entry in `TABS` and a `draw_<tab>` method in `AudioLab.lua`, built from `Scripts/Lab/
  LabUI.lua` (labels and buttons that wrap, hit-tested with `ui.mouse()`).
* Music and voices (AudioGen B and C) get tabs of their own when they come.

## Known limits

* Footsteps follow a timer per gait (`Noises.footsteps[gait].interval`), not the feet in the animation: the lab
  shows how far apart they drift. Footsteps from the animation's foot contacts are a package of their own.
* No room reverb and no occlusion by walls beyond doors' `SoundLoss`: the engine does not model them yet.
* The lab's panel is in English like the rest of the HUD (the HUD font, Roboto since 2026-12-01, has the Polish letters).
* `ui.mouse()` matches the HUD in the runtime, where the viewport fills the window; in the editor's play mode the
  panel may not line up with the mouse.

## Tests

`DemoProject/Drives/AudioLab.jsonl` drives the lab as the owner plays it (walk and the camera following, Tab, the
panel's tabs, a distance, a clip, a loop, silence, a far door, F on a door of the wall), windowed before a hand-over
and headless in CTest (`Scene.AudioLabDrive`). `AudioLab: ambience to choose, a wall of doors...` (LevelTests): every loop plays as ambience, each door of the wall
plays its own variant, the far doors cycle, every floor is under the thief where its lamp says, a drop from the ledge
lands with a wooden step on wood, the panel stops the thief and plays a clip 8 m ahead, every clip the lab lists
decodes. `LabTests` (Tools.AudioGen): `lab.py` copies only clips that passed and lists them by sound.
