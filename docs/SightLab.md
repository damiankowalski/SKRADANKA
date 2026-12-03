# The sight lab

`Scenes/SightLab.pscene` answers one question at a time: against which wall, in which light, does a guard make the
thief out? Twelve corridors stand side by side, one scenario each. In each corridor a guard at the open end faces in.
The thief's mark is 9 m in front of him, and the end wall, the one the guard sees the thief against, is 2 m behind
the mark. The lab is built by `Tools/BuildDemoProject.py` (`build_sight_lab`, `SIGHT_BAYS`) and run by
`Scripts/Lab/SightLab.lua`. The model behind it is described in `docs/Perception.md` ("Dressed as drawn").

```sh
build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/SightLab.pscene     # macOS
build\release\bin\PenumbraRuntime.exe --project DemoProject --scene Scenes/SightLab.pscene  # Windows
```

## Controls

| Key | Does |
|---|---|
| **Tab** | The panel (on the left). A corridor's button puts the thief on its mark, facing its guard, calms the guards and closes the panel. **stand** / **crouch** set his stance; **hall** takes him back behind the guards. |
| **R** | Through the guard's eyes: the camera moves to the eye of the guard in the thief's corridor, looking at the thief and the wall behind him. Press R again to get back to the thief. The thief holds still in this view, but **C** still crouches him. His fog of war is off meanwhile, so the picture is the guard's, not his. |
| **F2** | The readout (on the right). It shows the numbers of the guard in the thief's corridor: state and suspicion, the stimulus B (1 or more: registered), the contrast against its threshold, the thief's luminance Lp, the wall's luminance Lb, the visible points, the thief's clothes as drawn (`EffectiveReflectance`), the light gem and the guard's adaptation. |
| W A S D, C, Shift | Walk, crouch and run, as in the game (to step off the mark and back). |

The corridors are roofed and dark except for their own lamps. Every lamp casts shadows, and the dividers keep light
and sight out of the next corridor, so each guard sees only his own corridor. The guards are sentries (`Sentry.lua`)
that scan only 6° to each side and calm down 3 s after an alarm.

## The corridors and what they show

The mean albedos are the ones guards use: plaster 0.67, stone 0.10, dark wood 0.06, and the thief in his cloak 0.03.
The B values are the guard's peak over 20 s. Measured on a Mac with Apple Silicon in a release build, using
`playtest.py --routes Playtest/SightLab`. The routes stand the thief on each mark, once standing and once crouched.

| Corridor | Lamps | Standing | Crouched |
|---|---|---|---|
| plaster, no light | none | unseen (B 0.0) | unseen |
| plaster, wall lit | a spot washing the wall, its cone missing the mark | **seen** (B 7.1) | **seen** (B 6.1) |
| plaster, thief lit | a lamp over the mark, out of the wall's reach | **seen** (B 1.7) | **seen** (B 1.5) |
| plaster, both lit | a lamp between the mark and the wall | **seen** (B 9.0) | **seen** (B 7.6) |
| dark wood, no light | none | unseen | unseen |
| dark wood, wall lit | the spot | unseen, on the edge (B 1.02 at its peak) | unseen (B 0.7) |
| dark wood, thief lit | over the mark | **seen** (B 1.7) | unseen (B 1.5 for a moment) |
| dark wood, both lit | between | **seen** (B 1.2) | unseen (B 1.0) |
| stone, wall lit | the spot | **seen** (B 1.3) | **seen** (B 1.1) |
| stone, both lit | between | **seen** (B 2.1) | **seen** (B 1.8) |
| a lit doorway | a glowing opening behind the mark | **seen** at once (B 11.6) | **seen** at once |
| lit mist, dark wood | a bank of mist with a lamp in it | **seen** at once (B 11.4) | **seen** at once |

What the player learns:

* In the dark, no wall gives the thief away: with nothing lit, contrast cannot be seen.
* A lit pale wall shows his outline whether he stands or crouches.
* A lit dark wall hides him. Standing, he is on the edge; crouched, he is safe.
* Lit stone lies between plaster and dark wood: it still gives him away, crouched too.
* Lit himself in front of a dark wall, he is seen standing, but crouching (a smaller figure, less of him in the light)
  keeps him hidden against dark wood.
* A lit doorway or glowing mist behind him is the worst place to stand.

A guard registers B ≥ 1 only if it lasts: a moment's 1.02 or 1.5 does not raise his suspicion.

## Adding a corridor

Add a line to `SIGHT_BAYS` in `Tools/BuildDemoProject.py`: name, label, wall texture (any AssetGen texture stem) and
lamps (`""`, `"wall"`, `"thief"`, `"both"`). Then run `python3 Tools/BuildDemoProject.py`. The panel lists the new
corridor by itself. Add its routes under `DemoProject/Assets/Playtest/SightLab/`.

## Tests

* `PenumbraTests` "SightLab: the wall behind the thief decides" covers the scenarios with a clear margin through the
  panel's own action: unlit walls hide the thief, lit plaster gives him away standing and crouched, lit dark wood
  hides him crouched, and a lit thief, the doorway and the mist are all seen.
* `DemoProject/Drives/SightLab.jsonl` (CTest `Scene.SightLabDrive`) plays the lab as the owner does: Tab, a corridor,
  the guard's eyes, crouching, the mist, the hall. It is run windowed on the Mac before a hand-over and headless in
  CTest.
* Every corridor has its playtest routes:
  `python3 Tools/Playtest/playtest.py --scene Scenes/SightLab.pscene --routes Playtest/SightLab --seeds 3`.
  The guards are still and the routes have no jitter, so 3 seeds are enough.
