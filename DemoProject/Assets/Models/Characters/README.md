# Demo characters

| File | What it carries |
|---|---|
| `Thief.glb` | The thief: the ranger's outfit in dark, earthy colours (umber cloth, dulled leather), a black hood and a black cloak (`Cloak`, modelled by `ImportCharacters.py`, skinned to the spine and the thighs: it moves with the body and does not flutter), a face (eyes, eyebrows), no pauldron. |
| `Male.glb` | Every other man: the ranger's outfit in the watch's slate-blue livery (with a pauldron and a hood), the peasant's clothes, the face, three hair styles (`Hair_SimpleParted`, `Hair_Buzzed`, `Hair_Beard`); headwear modelled by `ImportCharacters.py` (`HATS`): a felt hat (`Hat_Felt`), a red wool cap (`Hat_Cap`) and the watch's kettle helmet (`Helmet_Kettle`), rigid on the head bone, with the hair under them trimmed (`Hair_Under_SimpleParted`, `Hair_Under_Buzzed`). A brown wool cloak (`Cloak`, "Cloaks" below), worn by the hooded townsmen. A ponytail and a tonsure (`Hair_Ponytail`, `Hair_Tonsure`, "Hair styles" below). Armour modelled by `ImportCharacters.py` (`"armour"`, "Armour" below): the watch's quilted gambeson (`Armour_Gambeson`, worn in place of `Ranger_Body`) and the sergeant's steel breastplate (`Armour_Breastplate`, over it). Characters hide what they do not wear (`MeshComponent.HiddenNodes`, `Tools/BuildDemoProject.py`: watchman, sergeant, cook). Three colourings, material variants (`MeshComponent.Variant`): `Red`, `Green`, `Grey` (below). |
| `Female.glb` | The women (the maid, townswomen): the ranger's outfit in the livery's colours (pauldrons, a hood) and the peasant's clothes (a tunic over leggings, its gloves and the boots' shafts parts of their own, `Peasant_Gloves`, `Peasant_Shafts`) on the female head (`Superhero_Female`, its eyes and eyebrows), three hair styles (`Hair_Buns`, `Hair_Long`, `Hair_BuzzedFemale`); the maid's dress (`Dress_*`: a green linen dress to mid-calf over a cream one to the ankles, a cord belt, `ImportCharacters.py`), her braid (`Hair_Braid`); a moss-grey wool cloak (`Cloak`, "Cloaks" below), worn by the hooded townswomen; the woman in white's blouse, skirt and sash (`Blouse_*`) and long wavy hair (`Hair_Loose`, `Hair_Loose_Back`); a ponytail and a braid down the back (`Hair_Ponytail`, `Hair_Braid_Back`, "Hair styles" below); the felt hat and the cap over trimmed hair (`Hat_Felt`, `Hat_Cap`, `Hair_Under_Long`, `Hair_Under_BuzzedFemale`); bare hands (`Hands`, the female body's forearms and hands); characters hide what they do not wear (`BuildDemoProject.py`: `MAID`, `TOWNSWOMAN`, `HOODED_TOWNSWOMAN`). The same variant names as `Male.glb` (the livery, the shirt and the hair) and the same face shapes. |
| `Witch.glb` | The forest witch ("The forest witch" below): the female head with grey hair and an aged face, her dress, skirts, shawl, hood and scarf (`Witch_*`), bare hands, the peasant's shoes; no variants. |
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

The pack's head is low-poly: the import subdivides the face once (Catmull-Clark, about 14,000 triangles more a
character) before its shapes are made, and the shapes carry their normals (2026-12-17).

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

## The body's shape

`Male.glb` and `Female.glb` also carry `Body_Stout` (`BODY_SHAPES`, `add_body_shapes` in `Tools/ImportCharacters.py`):
every skinned part pushed away from the bones it is weighted to, by each bone's amount in `BODY_STOUT` (the belly about
20 cm forward, the hips, thighs and upper arms several centimetres, the neck a little), so the body and every layer of clothes over it
move alike and stay in their order. The tavern's barmaid wears it at full weight with a round face (`FACES["barmaid"]`);
checked in the sitting, talking, picking-up and pointing clips. About 0.5-0.8 MB a file.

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
| `Jog` (the thief's sprint) | Jog_Fwd_Loop, reworked (`RUNS`) | `Interact` | Interact |
| `Run` (the thief's run, a guard's hurry) | the jog, reworked, a calmer arm swing (`RUNS`) | | |
| `Sprint` (a guard's chase) | Sprint_Loop, reworked (`RUNS`) | `Catch` (a guard seizing the thief) | Punch_Cross |
| `Crouch_Idle`, `Crouch_Walk` | Crouch_Idle_Loop, Crouch_Fwd_Loop | `Takedown` (the blackjack) | Punch_Jab |
| `Jump`, `Jump_Start`, `Jump_Land` | Jump_Loop, Jump_Start, Jump_Land | `Shoot` (the hand crossbow) | Pistol_Shoot |

Kept for later: `Idle_Lantern`, `Idle_Torch`, `Idle_FoldArms`, `Idle_Talking`, `Walk_Carry`, `Sitting_Enter/Idle/Exit`,
`PickUp`, `Chest_Open`, `Fixing_Kneeling`, `Throw`, `ClimbUp`, `Roll`, `Hit_Chest`, `Hit_Head`, `Sword_Idle`,
`Sword_Attack`. A new clip is a line in `CLIPS`; run the import and `python Tools/BuildDemoProject.py`.

`Scripts/AI/Clips.lua` gives each moving clip its **ground speed** (m/s at rate 1: how fast the ball of a foot goes back
while it is on the ground) and its **contact** (the part of the cycle a foot is down). Every gait begins as the left foot
comes down (`from_strike`; the import stops when a clip is out of step). `Scripts/Shared/Locomotion.lua` plays them: the
rhythm from the speed, as people step, the rest by the stride's length, so feet do not slide.

**The runs** (`RUNS`, `run_gait`, 2026-12-31): the library's jog and sprint are leaps (a foot down for 0.08-0.11 s, the hips
bobbing 13-23 cm, made for 6 and 9 m/s). Each is rebuilt for the speed the game runs at (3.0, 5.0 and 3.8 m/s): the ball of
the foot goes back at exactly that speed on the floor for as long as a runner's does (0.27, 0.20, 0.23 s), the bob and the
feet's lift smaller, the legs by two-bone IK; the trunk, the arms, the feet's angles and the knees' side stay the library's.

## What they carry

Props made by PropGen (`Models/Props/weapon`, `Models/Props/lantern`) hang on bones through sockets (`SOCKETS` in
`Tools/BuildDemoProject.py`, `Scripts/AI/Sockets.lua`; `Scripts/AI/Props.lua` moves them): the thief's crossbow on
his back (in his right hand while he aims, his upper body holding the `Shoot` pose over the walk) and blackjack at his
right hip (in his hand for the swing); the watch's swords at the left hip; a watchman's lantern in his right hand, the
arm held up by a layer (`Idle_Lantern` over `clavicle_r`), dropped with its light when he falls.

## The maid's dress

The maid (the owner, 2026-12-04, after a photo) wears a green linen dress to mid-calf with short sleeves and a V neck
trimmed in cream embroidery, over a cream underdress with long sleeves and a skirt to the ankles, a rust braided cord
belt tied in front with hanging ends, a brown braid over her right shoulder and bare hands; townswomen keep the tunic,
the gloves and the leggings. `ImportCharacters.py` (`"bare_hands"`, `"boot_shafts"`, `"skin"` and `"dress"` in
`CHARACTERS`):

* `dress_from_body`: the bodice and sleeves are copies of the female body, so they keep its skinning: `Dress_Bodice`
  (green, the trim a band along the V and round the neck, `M_Dress_Trim`), `Dress_Sleeves` (cream, to the wrists) and
  `Dress_Skin` (the skin left in the V and on the neck); each pushed out along its normals, cut straight with planes;
* `add_dress`: `Dress_Underskirt` (cream, from below the waist to the ankles, 7 cm) and `Dress_Overskirt` (green, from
  the waist to mid-calf, 34 cm), modelled around the legs in the idle and kept clear of each other, skinned to the
  pelvis and, below the hips, more and more to the thighs (at the hem 85% in front, where the knees push it when
  she crouches, runs or jumps, 30% behind); `Dress_Belt` (a cord round the waist, a knot and two ends lying
  on the skirt); `Hair_Braid` (a tube from the back of the head over the shoulder, skinned to the head, neck and
  clavicle);
* `split_gloves`: the peasant's arms are a sleeve and a glove; every mesh island wholly beyond the elbows (the glove
  and its buckles) becomes `Peasant_Gloves`, so a character shows or hides them;
* `hands_of`: the female body's forearms and hands from 3 cm inside the sleeves' ends become `Hands` (the face's skin);
* `split_shafts`: the boots' shafts and straps (every face wholly above 20 cm) become `Peasant_Shafts`, so the maid
  wears the shoes only: under the skirts the shafts would show through where the knees come forward;
* `fairer`: the female skin made fairer (the pack's lighter skin is barely lighter); every woman shares it.

Under the skirts she wears the peasant's dark leggings as stockings (`Peasant_Legs`), so wherever the hem lifts (a
crouch, the run) there are shins above the shoes. No cloth simulation: the skirts do not flutter, the front lifts
with the knees like a stiff bell, and in the jump a knee can show through at the side. The hair keeps its shared colour (`Hair_Long` is darker
than the braid). Female.glb was 78,200 triangles, 11.7 MB, before the woman in white.

## The woman in white

After the owner's second photo (2026-12-04): a loose white linen blouse with a round neck and full sleeves gathered at
the wrists, a long black skirt to the ankles under a wide black sash, stockings and shoes, and long wavy chestnut hair
down her back. `ImportCharacters.py` (`"blouse"` in `CHARACTERS`):

* `blouse_from_body`: `Blouse_Body` (the female body from the hips to a round neck, pushed out and blousing above the
  sash) and `Blouse_Sleeves` (from the shoulders to the wrists, full in the middle, gathered at the cuffs), copies of
  the body, so they keep its skinning; the neck's skin is the maid's `Dress_Skin`;
* `add_blouse`: `Blouse_Skirt` and `Blouse_Sash`, shells like the maid's skirts (`skirt`), skinned to the pelvis and
  the thighs;
* `add_hair_curtain`: `Hair_Loose` (the pack's `Hair_Long` in her own colour) and `Hair_Loose_Back`, a curtain of waves
  hanging from under it down the back to 1.1 m, its locks' ends uneven, skinned to the head above the neck and the
  chest and clavicles below.

No cloth or hair simulation: the hair moves with the head and the chest. In the run the skirt opens between the legs.
Female.glb with her is 97,300 triangles, 12.8 MB.

## Hair styles

E5 (2026-12-05), `ImportCharacters.py` (`"styles"` in a file's spec):

* `Hair_Tonsure` (`Male.glb`): `Hair_Buzzed` with a round patch shaved off its crown (`add_tonsure`; whole hair
  cards removed, so its edge follows them). It shows from above, as the game's camera sees it.
* `Hair_Ponytail` (`Male.glb`, `Female.glb`) and `Hair_Braid_Back` (`Female.glb`): tails worn with the drawn-back
  style they grow from (`Hair_Buzzed`, `Hair_BuzzedFemale`; a look shows both). Each has a leather band where it is
  tied (`M_Hair_Band`). The ponytail is an oval tube, full below the band and tapering to its end. The braid is three
  strands crossing round its middle, with a band and a short tuft at its end (`add_tail`). They hang straight from the
  tie and rest on the backs of the clothes (`TAIL_OVER`). They are skinned as what they lie on: each vertex takes the
  head's, neck's, spine's, clavicles' and pelvis's weights of the six nearest vertices of the head, the hair and the
  clothes (`TAIL_BONES`). They are drawn with their cap's hair material, so the colourings dye them with it.

`LevelTests` poses the tails in every clip: below the band they sink into the tunic or the jerkin in fewer than one
sample in forty, never by 2.5 cm. No hair simulation: they swing with the head and the back, not on their own.

## Cloaks

E4 (2026-12-05): one builder (`add_cloak` in `ImportCharacters.py`, `"cloak"` in a file's spec: the hem's height, the
colour, the parts it is shaped round) makes the thief's black cloak and the townsfolk's (`Male.glb` brown, `Female.glb`
moss-grey, shaped round the ranger's and the peasant's outfits so either fits under). Open at the front, from the neck to
below the knees; its outline is the figure's in the idle, smoothed but never inside it, then 2.5 cm off and flaring
toward the hem. Skinned to the spine, the clavicles and the pelvis, and below the hips 85% to the thighs, each side its
own (the middle both): it moves with the body and does not flutter (no cloth simulation). A test poses each in every
clip: a knee or a calf swung back hard (a throw, a climb, a sprint) passes through it for a moment, fewer than one
sample in four hundred. 8,400 triangles each.

## Armour

E3 (2026-12-05), in `Male.glb`, `ImportCharacters.py` (`"armour"` in its spec, `add_armour`):

* `Armour_Gambeson`: the livery's body (all of it, so its clasps and patches stay under) and its sleeves to the
  elbows, copies that keep their skinning, pushed out along their welded normals (more at the collar and the skirts),
  wrapped in quilted diamonds (`quilting`, cylindrical UVs safe across the back seam). Its own colour in every
  colouring. The watchmen wear it in place of `Ranger_Body`.
* `Armour_Breastplate`: a smooth closed shell round the chest and the back (`add_breastplate`: the torso's outline,
  smoothed, 2 cm off it and more under the arms, a ridge down the front, the lower edge flared over the belts), high
  at the front and the back, low under the arms; matte steel. Each vertex takes the spine's and the pelvis's weights
  of the eight tunic vertices nearest it, so it twists with the body. The sergeant wears it over his tunic.

`LevelTests` poses both in every clip: the gambeson never sinks into the livery; the torso stays inside the plate but
for a few vertices folding up to 2 cm in, bent double in the sword's cut and a throw.

## The forest witch

After the owner's photo 3 (2026-12-05): an old woman of the woods. Her own file, `Witch.glb` (53,900 triangles,
6.6 MB), so her grey hair (`"hair_colour"`), her pale, greyed skin (`"skin"`) and her aged face leave `Female.glb` and
its colourings alone. `ImportCharacters.py` (`"witch"` and `"age"` in `CHARACTERS`):

* `witch_from_body`: `Witch_Dress` (the body from the hips to a round neck), `Witch_Sleeves` (loose, wider toward the
  wrists) and `Witch_Cuffs` (frayed burlap over their ends), copies of the female body, so they keep its skinning;
* `add_witch`: `Witch_Skirt` to the ground, `Witch_Overskirt` over it with a torn, uneven hem, `Witch_Cord` at the
  waist (shells, `skirt`); `Witch_Shawl`, a triangular shell over the shoulders, its point low on the back, its ends
  in front (`reach`: a garment shaped vertex by vertex, every column its own length); `Witch_Hood`, a dome over the
  head and `Hair_Long`, open round the face, falling into a short cape (skinned like long hair); `Witch_Scarf`, wool
  tubes wound twice round the neck, a knot and two ends;
* `age_face`: lines of age painted into the skin's colour image where the face maps onto it (crow's feet, sunken eyes,
  the forehead, the folds from the nose to the mouth and the chin), from the face's landmarks, mirrored.

She carries the PropGen staff (`Models/Props/staff/staff_witch.glb`) upright in the right hand (the `staff` socket),
its orb lit by a warm point light (`STAFF_LIGHT`). No cloth simulation, no stooped walk (she moves with the women's
clips), the hand does not close round the staff, which swings with the arm.

## Not yet (the characters' package, part 2)

* Armour (the free outfits have none), hats; LODs (30,000-48,000 triangles a file today).
