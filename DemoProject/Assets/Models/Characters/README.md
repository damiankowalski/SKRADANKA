# Demo characters

| File | What it carries |
|---|---|
| `Thief.glb` | The thief: the ranger's outfit in dark, earthy colours (umber cloth, dulled leather), a black hood and a black cloak (`Cloak`, modelled by `ImportCharacters.py`, skinned to the spine and the thighs: it moves with the body and does not flutter), a face (eyes, eyebrows), no pauldron. |
| `Male.glb` | Every other man: the ranger's outfit in the watch's slate-blue livery (with a pauldron and a hood), the peasant's clothes, the face, three hair styles (`Hair_SimpleParted`, `Hair_Buzzed`, `Hair_Beard`). Characters hide what they do not wear (`MeshComponent.HiddenNodes`, `Tools/BuildDemoProject.py`: watchman, sergeant, cook). Three colourings, material variants (`MeshComponent.Variant`): `Red`, `Green`, `Grey` (below). |
| `Female.glb` | The women (the maid, townswomen): the ranger's outfit in the livery's colours (pauldrons, a hood) and the peasant's dress on the female head (`Superhero_Female`, its eyes and eyebrows), three hair styles (`Hair_Buns`, `Hair_Long`, `Hair_BuzzedFemale`); characters hide what they do not wear (`BuildDemoProject.py`: `MAID`, `TOWNSWOMAN`, `HOODED_TOWNSWOMAN`). The same variant names as `Male.glb` (the livery, the shirt and the hair) and the same face shapes. |
| `Characters.json` | The import's report: triangles, size and mesh nodes per file, every clip with its length and ground speed. |

All are built from Quaternius's free "Standard" packs, all **CC0 1.0** (public domain; crediting Quaternius,
quaternius.com, is appreciated but not required):

* Universal Base Characters (the heads of `Superhero_Male` and `Superhero_Female`, their eyes and eyebrows, the hair styles);
* Modular Character Outfits - Fantasy (`Male_Ranger`, `Male_Peasant`);
* Universal Animation Library 1 and 2 (the clips).

`Tools/ImportCharacters.py <folder with the packs>` builds them in Blender 4.5 LTS (in the background) and writes
`Scripts/AI/Clips.lua`. The packs stay outside the repository (on the owner's Mac: `~/AI/quaternius`). What it does:

* one 65-joint skeleton with Unreal's bone names (`pelvis`, `spine_01..03`, `Head`, `upperarm_l`, `thigh_r`...); the
  ragdoll knows these names as well as Blender's (`Animation/RagdollSystem.cpp`);
* the base body cut down to its head (the vertices weighted to `Head` and `neck_01`), since the full body pokes
  through clothes; hair, which the pack parents to the head bone, is skinned to it;
* the outfit's green recoloured, the hair (white in the pack, meant to be tinted) dark brown; textures scaled down
  (outfits 1024 px, skin and hair 512) and stored as JPEG, the hair's (alpha) as PNG;
* 1.8 m tall at scale 1, facing +Z like every glTF (the scenes turn them 180 degrees).

## Faces

Every file carries nine face shapes (glTF morph targets, Blender shape keys): `Jaw_Wide`, `Chin_Strong`, `Nose_Big`,
`Brow_Heavy`, `Cheeks_Full`, `Cheeks_Hollow`, `Head_Wide`, `Head_Narrow`, `Face_Long`. A character blends them in with
`MeshComponent.Shapes` (`{Name, Weight}`; Lua `mesh.set_shape`). `Tools/ImportCharacters.py` makes them (`FACE_SHAPES`,
`face_offsets`): smooth offset fields around landmarks it finds on the head (the nose tip, the chin, the eyes), applied
alike to every part of the head (face, eyes, brows, hair, beard, hood), so a beard follows a wider jaw. Positions only,
millimetres to 3 cm; nothing wider than the head or below the neck moves. About 0.2 MB a file.

The faces characters wear are `FACES` in `Tools/BuildDemoProject.py` (written to `Scripts/AI/Faces.lua`): plain, broad,
gaunt, heavy, stern, beaky, round. Each guard and servant gets one by the crc32 of its entity's name, so they differ
and stay the same from build to build; the thief keeps his own. A new face is a line there; a new shape a line in
`FACE_SHAPES` and `face_offsets`, then the import.

## Colourings

`Male.glb` and `Female.glb` carry material variants (glTF `KHR_materials_variants`); a character picks one with
`MeshComponent.Variant` (Lua `mesh.set_variant`), empty for the file's own look (slate-blue livery, undyed shirt, dark
brown hair). Each changes three colour images together, the other maps shared:

| Variant | The watch's livery | The peasant's shirt | Hair (and eyebrows) |
|---|---|---|---|
| `Red` | crimson | madder red | black |
| `Green` | moss green | pale green | ginger |
| `Grey` | grey | grey-blue | grey |

They are `"variants"` in `CHARACTERS` (`Tools/ImportCharacters.py`): Blender recolours copies of the pack's images,
and `add_material_variants` adds them to the exported file with a material per variant (about 0.4 MB a variant). The
thief has one look. A new colouring is a line there; run the import.

## Clips

The game's names, from the library's (`CLIPS` in the import script). The scripts use these names only.

| Game name | From | Game name | From |
|---|---|---|---|
| `Idle` | Idle_Loop | `Death` | Death01 |
| `Walk` | Walk_Loop | `Death_Pose` | Death01's last frame, held (authored) |
| `Walk_Formal` (the watch's rounds) | Walk_Formal_Loop | `Look_Around` | four idles with a head-and-chest sweep (authored) |
| `Jog` (the thief's sprint) | Jog_Fwd_Loop | `Interact` | Interact |
| `Run` (the thief's run) | the jog with a shorter stride and arm swing (authored, `RUN_STRIDE`) | | |
| `Sprint` | Sprint_Loop | `Catch` (a guard seizing the thief) | Punch_Cross |
| `Crouch_Idle`, `Crouch_Walk` | Crouch_Idle_Loop, Crouch_Fwd_Loop | `Takedown` (the blackjack) | Punch_Jab |
| `Jump`, `Jump_Start`, `Jump_Land` | Jump_Loop, Jump_Start, Jump_Land | `Shoot` (the hand crossbow) | Pistol_Shoot |

Kept for later: `Idle_Lantern`, `Idle_Torch`, `Idle_FoldArms`, `Idle_Talking`, `Walk_Carry`, `Sitting_Enter/Idle/Exit`,
`PickUp`, `Chest_Open`, `Fixing_Kneeling`, `Throw`, `ClimbUp`, `Roll`, `Hit_Chest`, `Hit_Head`, `Sword_Idle`,
`Sword_Attack`. A new clip is a line in `CLIPS`; run the import and `python Tools/BuildDemoProject.py`.

`Scripts/AI/Clips.lua` gives each moving clip its **ground speed** (m/s at rate 1, measured from the planted foot):
`Actor.animate` and `Player:update_animation` play a clip at `speed / ground_speed`, so feet do not slide.

## What they carry

Props made by PropGen (`Models/Props/weapon`, `Models/Props/lantern`) hang on bones through sockets (`SOCKETS` in
`Tools/BuildDemoProject.py`, `Scripts/AI/Sockets.lua`; `Scripts/AI/Props.lua` moves them): the thief's crossbow on
his back (in his right hand while he aims, his upper body holding the `Shoot` pose over the walk) and blackjack at his
right hip (in his hand for the swing); the watch's swords at the left hip; a watchman's lantern in his right hand, the
arm held up by a layer (`Idle_Lantern` over `clavicle_r`), dropped with its light when he falls.

## Not yet (the characters' package, part 2)

* Armour (the free outfits have none), hats; LODs (30,000-48,000 triangles a file today).
