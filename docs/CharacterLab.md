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
| **The figures** | The thief, a watchman, the sergeant, the cook (servants and townsmen wear the same) and the maid (`Female.glb`: a green linen dress to mid-calf over a cream one to the ankles, a cord belt, a braid, bare hands; townswomen wear the tunic over leggings, with gloves) and the woman in white (a loose white blouse, a long black skirt under a sash, long wavy hair), 2.5 m apart under a lamp each, facing the start. |
| **The cast** | Behind the figures, a second row, drawn while the Cast tab is chosen (nine more characters and their lamps cost every frame): every character of the levels as it stands in them (`CAST` in `BuildDemoProject.py`, `Scripts/AI/Cast.lua`): each with its file, look, face and what it carries, under a lamp, labelled. The same people stand in `Scenes/CharacterStudio.pscene`, where the gallery's pictures are taken (the asset library's Characters, `Tools/AssetLibrary/README.md`). |
| **The thief** | Walk (W, A, S, D: 1.6 m/s), run (Shift: 3 m/s, the jog with a shorter stride), sprint (Alt + Shift: 5 m/s, the jog), sneak (C), jump (Space): his clips and how fast his feet go. |
| **The panel** | Tab: the mouse is free and the thief stands still. **Clips**: any clip on every figure, looping or once, at x0.25 to x2. **Light**: the lamps, the moon only (night, as a guard sees them) or bright. **Turn**: facing you, a side, the back, or spinning. **Hands**: what they carry, on their bones (`BoneAttachment`, sockets in `Scripts/AI/Sockets.lua`): the thief's crossbow on his back and blackjack at his right hip, the watch's swords at the left hip, the watchman's lantern held up in his right hand. **carried** as in the game; **thief aims**: the crossbow in his hand, his upper body holding the shot (a layer of `Shoot` over `spine_02`) whatever clip the legs play; **nothing** hides them. The lantern arm: **held up** (a layer of `Idle_Lantern` over `clavicle_r`, the lantern hanging plumb) or **swinging** with the clip. **Colours**: the material variants of the figures' files (`Mesh.Variant`): **default**, **Red**, **Green**, **Grey** (the watch's livery, the peasant's shirt and the hair together; the thief has one look) or **mixed**, each man another one, as a crowd. **Faces**: the face shapes (`Mesh.Shapes`, morph targets): **as cast** (each figure's own face: the watchman broad, the sergeant stern, the cook heavy, the thief his own), every face of `Scripts/AI/Faces.lua` on all of them, or one shape at full weight (`Jaw_Wide`, `Nose_Big`...) to judge it; walk up to them (W) to see. **Wardrobe**: the looks of `Scripts/AI/Wardrobe.lua` (`WARDROBE` in `BuildDemoProject.py`: which parts of its file a character shows, `Mesh.HiddenNodes`): **as cast**, or one look on every figure whose file has it (the thief with or without his cloak; the watchman in his kettle helmet or bare-headed, sergeant, cook in his cap, a hooded townsman, a townsman in a felt hat, a ranger on the men; the maid, a townswoman, hooded, in a felt hat or a cap, a huntress, hooded or not, on the maid). **Cast**: a button per character of the second row: the thief steps up to it (3 m in front, a step to the left) and the panel shows its card: who it is, its file and face, what it carries, where it comes from, the levels it stands in and its own attributes. |

Top left: the clip, how it plays, the speed and the light.

## Adding to it

* **A character**: a line in `CHARACTER_LAB_FIGURES` (`Tools/BuildDemoProject.py`).
* **A cast member**: an entry in `CAST` (`Tools/BuildDemoProject.py`): id, name, look, face, role, source and free-form `attributes` (any `(name, value)` pairs, shown on its card and in the library); run the script, then render its pictures (`Tools/AssetLibrary/README.md`, "For agents").
* **A clip** appears by itself: the panel lists `Scripts/AI/Clips.lua`, which `Tools/ImportCharacters.py` writes.

## Tests

`DemoProject/Drives/CharacterLab.jsonl` drives the lab as the owner plays it (the thief walks, jogs and sneaks, Tab,
a clip, a speed, the moon, a turn, the props on their bones, the thief aiming on a walk, the lantern arm held and swinging, nothing, the colourings: Red, mixed, default, the faces: as cast, one shape, gaunt, seen close, the wardrobe: the maid hooded, the huntress, the men hooded, as cast with the helmet and the cap, the felt hats, the death from the side, the Cast tab: the second row appears, the thief steps up to the maid and to the forest witch, her staff lit, to a watchman in his gambeson and the sergeant in his breastplate, to the hooded townsman and townswoman in their cloaks, to a lay brother and a townswoman with a braid), windowed before a hand-over and headless in CTest
(`Scene.CharacterLabDrive`). `CharacterLab: every clip plays on every character...` (LevelTests): every clip of
`Clips.lua` is in every model and plays on every figure, the parts characters hide exist, each is 1.7-2.0 m tall.
`CharacterLab: Male.glb's and Female.glb's colourings...` (LevelTests): every variant gives the clothes and hair another colour
image (the same normal and roughness maps) and leaves skin and eyes alone; the panel sets them. `Characters: every file
carries the face shapes...` (LevelTests): nine shapes in each file, millimetres to 3 cm, nothing below the neck moved;
`Faces.lua` uses only them; the levels' characters show shapes their file has, at least three different faces each, the mission two women (the maid, a woman at the tavern).
`CharacterLab: the cast (Scripts/AI/Cast.lua) stands in the second row...` (LevelTests): every cast member stands in
the lab dressed in its file, the Cast tab steps up to one, the maid wears in the lab and the studio what she wears in
`Mission1`. `Tools/AssetLibrary/tests`: the cast's four pictures and its places in the library.
`CharacterLab: every look of Scripts/AI/Wardrobe.lua...` (LevelTests): every part a look shows is a node of its file;
the Wardrobe tab dresses the figures whose file has the look and leaves the others; the tavern's hooded townsman.
