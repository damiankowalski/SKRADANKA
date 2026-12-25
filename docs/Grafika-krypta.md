# Brief: the crypt's picture, brought up to the browser demo

Status: **draft from the owner, 2026-12-24**. Written by an agent in another project after reading this repository
(`cf3748f`), the demo in `../SKRADANKA-web` and the chapel render in `../SKRADANKA-kaplica`. Nothing here has been built or run in Penumbra.

* **[C]** read in the code, a scene file or a document of this repository or the demo.
* **[J]** a judgement or an estimate. Measure it before relying on it.

## What the owner wants

The owner had the crypt rendered in Blender and then rebuilt as a walkable scene in the browser (Three.js). He finds its
**standard version far better than Penumbra's picture today** and wants the game to get close to it:

1. the stone, depth and light of the standard version. The demo's "Ultra" mode is not the target;
2. light that still lives: a guard walking with a lantern, torches the player can put out;
3. Windows with an RTX 3060 as the minimum machine, and at least 30 fps on his M1 Pro for testing;
4. added later the same day: the **thief himself**. He calls the look of the thief in the chapel render "a big leap in quality" and
   wants it as the reference. See "The thief", a stage of its own.

He decides after each stage whether to go on. **Do stage 1 only, then stop and show him.**

| The game today (`Drives/Catacombs.jsonl`, `2_crypt`) | The target: the browser demo, standard version |
|---|---|
| ![now](Grafika-krypta/game_now_crypt.jpg) | ![target](Grafika-krypta/target_hero.jpg) |

| Target: the passage, a lantern in the haze | Target: the floor's relief |
|---|---|
| ![passage](Grafika-krypta/target_a.jpg) | ![floor](Grafika-krypta/target_c.jpg) |

The Blender render both were judged against: [`render_blender.jpg`](Grafika-krypta/render_blender.jpg).

**What makes the target work [J]**: stones with real relief that catch light on their edges; warm light against cold;
haze that separates near from far; a bright place to look at (the guard) behind a dark foreground.

## Why the game looks flatter

| | The game [C] | The demo [C] |
|---|---|---|
| Triangles | crypt shell 3,604, sarcophagus 576 | about 990,000 in all: floor 60,000, walls 190,000, columns and sarcophagus 130,000, passages and shelves 90,000, figures 190,000, bones 330,000 |
| Relief of the stone | normal map only | the same textures, displaced by up to about 2 cm, plus a normal map |
| Lamps in the crypt | one candle, (1, 0.7, 0.4), and the watchman's lantern when he passes | three candle groups, a lantern, cold light from the passage and one cold light on the thief |
| Air | the level's fog is kept out (`CatacombsFogClear`) | low, uneven haze lit by the lamps |
| Scene settings | default SSAO, no colour grading | AgX High Contrast curve, vignette, bloom, grain |

Things worth knowing before starting:

* **Parallax does not reach the crypt.** `Mesh.hlsl` has parallax occlusion mapping, but the depth is set only from a
  `MaterialComponent` (`SceneRenderer.cpp`, `draw.Constants.Parallax`). Models drawn with their own glTF materials, as all
  the catacombs' masonry is, get 0. The height map is already in the red channel of their `_mr` textures. A
  `MaterialComponent` is no way round it: it replaces all of a model's materials with one. [C]
* **One `Room` covers all the catacombs**: 40.4 x 3.04 x 32.4 m. The probe grid is capped at 24 per side
  (`BounceLight.cpp`, `MaxProbes`), so probes stand about 1.7 x 1.35 m apart instead of 0.75. That is too coarse for
  a crypt whose vault bays are 2.6 m wide. [C]
* **`CATACOMB_SKY` is 1.0 on purpose** ("a passage in full black cannot be played"). It lays an even light with no
  source over everything. It is also where `docs/research/EngineReview.md`, problem 2, applies: on screen the sky map gives far
  more light than the guards assume. [C]
* **The `Environment` belongs to the whole scene.** In `MayorsManor.pscene` the catacombs share exposure, SSAO, grading and
  wetness with the garden and the manor. The `Cellar` preset cannot simply be applied. [C]

## Answers from the code

**Are walls and maps fixed?** Yes, in the catacombs: floor and walls are box colliders without a `RigidBody`, so static, and nothing
in the crypt moves but people. In the rest of `MayorsManor` the moving bodies are doors, the front gate and the
leftovers cart. Baking against the masonry is safe; baking against doors is not. [C]

**Which lights can the player put out?**

| | State [C] |
|---|---|
| `Prefabs/Torch.pprefab` (Stealth, Cloister, FeatureTest) | yes: a water bolt puts it out, a fire bolt lights it again |
| Lamps on a `LightSwitch` (Stealth's hall) | yes; a calm guard turns them back on |
| Every candle and lamp in the slice (`Tavern`, `Street`, `MayorsManor`) | **no**: none has a `StimResponse` or a switch |

So the crypt's candles cannot be put out today, though the player can carry water bolts. Making them respond is a gameplay change:
**ask the owner**, do not slip it into the art. The light must be ready for it either way. A drive can test it now with
`stim.set_lights(entity, false)`.

## What to bring over and what to leave

| From the demo | For the game |
|---|---|
| Displaced stone, bevelled edges | **Yes**, stage 1. The method, below |
| Warm / cold composition, colours | **Yes**, stage 1. Candles (1, 0.5, 0.17), lantern (1, 0.61, 0.27), cold (0.39, 0.54, 1), linear |
| Low, uneven haze | **Yes**, stage 1, with `FogVolume`. Unevenness needs noise the engine lacks (roadmap F2/F3) |
| Denser skulls | Yes, sparingly: today a skull is 1,452 triangles, a shelf 9,924 |
| Light baked per group of lamps | The idea is **already in the engine** as probes traced per lamp. See stage 2 |
| AgX tone curve | Not now: the engine's ACES curve is shared by every scene. Try grading first |
| Baked direct light and shadows | **No.** They stand still. Shadow maps already do this live |
| Lamp positions written into shaders, fog solved for those lamps only | **No**, browser only |
| Lights that touch only the thief, or skip the guard | **No.** Guards judge the thief by the light he stands in; it must be real light |
| Ultra: a mirrored second drawing, many samples a frame, depth of field | **No** |

The demo and its Blender scripts are a reference for the look and the method. **Do not copy their code** (AGENTS.md, "Never use code
from outside this repository as a reference"). The masonry, props and figures in it were made from this game's own files; the skulls were
generated by script. Its sources, to look at: `../SKRADANKA-web/NOTATKI.md`, `praca/disp.py` (displacement),
`../SKRADANKA-render/scripts/build.py` (the scene and its lights).

**Lessons from making it:**

* Displacement must fade to nothing at the edges where pieces meet. The demo has thin cracks at the passage's arch.
* Triangles smaller than a pixel sparkle. Skulls on far shelves need lighter levels of detail.
* Bevels on columns, arches and the sarcophagus did much for little: they give light an edge to catch. [J]

## Stage 1: one crypt, geometry and light

**Scope**: the crypt (`catacomb_crypt`, `column_crypt`, `tomb_sarcophagus`) and the first metres of the north passage seen from it, in
`MayorsManor.pscene`. Nothing else. No lightmaps, no reflections, no new characters (the thief has his own stage).

1. **Baseline.** Fixed views (below), without the HUD and the fog of war, on Medium and High, and the drive's budgets.
2. **Relief, tried two ways** on the same wall and floor, compared in pictures and milliseconds:
   * *a.* Parallax for glTF materials: carry a depth from the model's material to `DrawConstants::Parallax`. Small. No
     change to silhouettes or shadows. Start near 0.03 for walls (`SceneStandards.md`).
   * *b.* Real geometry: subdivide and displace LOD0 from the existing height maps, about 2 cm, and bevel columns, arches and the
     tomb. Through PropGen, whose Blender families already bevel.

   Expect *b* near the camera and on edges, *a* elsewhere. [J]
3. **Light**, in `Tools/BuildDemoProject.py` (scenes are generated, never edited by hand):
   * warmer candles; a cluster on the sarcophagus as a second warm place;
   * a cold light down the north passage with a visible source. The passage runs under the churchyard, so a grating with moonlight
     falling through it would fit. Propose it to the owner if it needs a new prop;
   * with real lamps in place, lower the sky light as far as the dark stays playable;
   * low haze with an `Add` `FogVolume`; damp floor with the `Wetness` of decals, which is local;
   * SSAO and grading are scene-wide: if changed, check the garden and the manor too. If the crypt needs its own, propose
     settings per room as a separate engine change.
4. **Compare, measure, stop.** Show the owner before and after beside the target.

**Rules for the geometry**

* PropGen's `big` budget is 5,000 triangles and `hero` 10,000 (`Tools/PropGen/config.json`), and the tests check them. Dense masonry
  needs a class of its own, with the owner told why.
* **Keep `_lod1` coarse and unchanged**: `CatacombVault_crypt` uses it as the vault's collider.
* Displace into the wall, not out of it. The colliding boxes lie on today's surface; feet must not sink or float by more than about
  a centimetre.
* Start with about 100,000 triangles for the whole crypt and raise it only while it shows. The demo's million is not a goal: it draws
  each triangle about once, while the game also draws them in the prepass and in shadow maps. The watchman's lantern
  redraws its map as it moves. [J]

**Views.** The demo's opening shot is taken from *behind the crypt's south wall*, which was removed for it, so the game cannot match it
exactly. The sarcophagus also stands elsewhere, and shelves were added. Match the mood, not the layout. Slice coordinates, metres; vertical
field of view about 43 degrees; yaw and pitch as in the drives:

| View | Position | Yaw, pitch | Shows |
|---|---|---|---|
| 1 | (7.65, -2.58, -1.15) | -7, -2 | the crypt towards the north passage |
| 2 | (8.0, -2.4, -6.0) | 0, -9 | the passage, the watchman coming |
| 3 | (6.7, -3.0, -3.3) | -34, -20 | the floor and a column's foot |
| 4 | the drive's `2_crypt` | as there | what the player sees |

Take view 1 in three states: candles lit; the crypt's candle put out; the watchman walking through with his lantern.

## The thief: a stage of its own, after stage 1

The order is a **proposal, not yet confirmed by the owner**: after stage 1 and apart from it, so that a new crypt and a new thief are not
judged in one picture. Independent of stages 2 and 3. Ask him before starting.

| The game today (`docs/art/characters/turnarounds`) | The target: face and cloth in the scene's light |
|---|---|
| ![thief now](Grafika-krypta/thief_now.jpg) | ![thief target](Grafika-krypta/thief_target_face.jpg) |

| Target: head, plain background | Target: the figure at the altar |
|---|---|
| ![head](Grafika-krypta/thief_target_head.jpg) | ![figure](Grafika-krypta/thief_target_figure.jpg) |

The shape alone, in false colours, for the folds: [`thief_target_shape.jpg`](Grafika-krypta/thief_target_shape.jpg).

**Reading the pictures.** The head shot is a preview: its red and black jersey is not part of the look, and its hood is paler than in the
scene. The chapel shot hides the legs; the shape picture shows them, kneeling. There is **no standing view, no back
view and no walking view** of this thief. The render has no belts, bracers or crossbow; assume the game's stay unless the owner says otherwise.

**What makes it better [J]**: a believable, lean face with an expression; hair under the hood instead of a bare forehead; a hood with
thickness and folds, deep enough to shade the face; a cloak that hangs in many folds.

| | The game's `Thief.glb` [C] | The render's thief [C] |
|---|---|---|
| Source | Quaternius, CC0 | MPFB / MakeHuman body, skin and clothes, CC0; hood and cloak made by script |
| Face | 17,064 triangles, 512 px skin | a human base mesh with a set expression, a painted-over skin texture, subsurface scattering |
| Hair | none under the hood, eyebrows only | 115,000 separate hairs, 1,500 in the eyebrows, up to 9,000 of stubble |
| Hood | 2,136 triangles | cloth simulation, 2,993 points before subdivision, 4 mm thick |
| Cloak | 8,444 triangles, colour texture only | cloth simulation, 18,990 points before subdivision, 4 mm thick |
| Whole | about 52,900 triangles, 65 joints, 36 clips | one frozen pose, no skeleton left |

**What can come over and what cannot**

| From the render | For the game |
|---|---|
| Face shape and expression | **Yes**: a new head mesh on the game's skeleton |
| Skin detail, stubble | **Yes**, baked into colour, normal and roughness maps. 512 px is too little up close; try 1024 or 2048 |
| Hair | **As cards**: strips with alpha-tested strands, a few thousand triangles, fringe and temples only, since the hood hides the rest. The separate hairs are **render only** |
| Hood | **Yes**: modelled folds, a real rim with thickness, the finest creases in a normal map |
| Cloak | **The hanging folds, yes**: large ones in the mesh, fine ones in a normal map. The simulated drape itself **no**: it fits one kneeling pose |
| Light passing through skin | **No** as rendered. The engine has no skin shading; wrap lighting (discussed in the roadmap) is a separate engine change, and only if the face still looks hard |
| Candle and stained-glass light on him | **No**: that is the scene, not the model. Judge the model in the character lab's light too |

**The render's files are a reference, not an import.** The body has another skeleton and the pose is frozen into it. Do not copy the scripts' code
(AGENTS.md). If the owner agrees to use MakeHuman's assets, build a fresh head from them and record source and licence as for the Quaternius
packs. To look at: `../SKRADANKA-kaplica/NOTATKI.md`, `scripts/postacie.py`, `postacie_z.blend`. **Open the `.blend` files as copies**;
`kaplica.blend` and `kaplica_4K.png` must not change.

**Must keep working [C]**

* the 65-joint skeleton with its Unreal bone names, the 36 clips, the ragdoll, and what hangs on bones (the crossbow);
* `Tools/ImportCharacters.py` builds the file: the new parts belong there, not in a hand-edited `.glb`;
* the face shapes move face, eyes, brows and hood together; new hair must follow them too;
* **guards judge him by the mean albedo of the model he wears** (`ReflectanceFromModel`, `docs/Perception.md`). New cloth, skin or hair changes stealth.
  Compare the number before and after and keep it close, or tell the owner;
* the cloak is skinned to spine and thighs and does not flutter. Deeper folds may cut into the legs: check walk, crouch, run, sprint, jump and lean.
  Cloth simulation in the game is not part of this stage.

**Order**: 1. head, skin and hair; 2. hood; 3. cloak. Show the owner after the first; the face decides most of it. [J]

**Budget [J]**: start from about 80,000 triangles for the whole thief (52,900 today) with a coarser level for distance if the
engine's character path allows one; check that first. Measure frame time with him near the camera, shadow maps included.

**Done when**

* the owner sees now, new and target side by side, in the lab's light and in the crypt, and says it is clearly closer;
* a camera 0.5 m from the face (`SceneStandards.md`) shows no hood or hair cutting through skin and no shimmer in the hair with TAA on;
* all clips play without the cloak or hood tearing through the body;
* the turnarounds are made again, the tests pass, and the playtester's results are reported as in stage 1.

## Stage 2: light that is both baked and alive

Only after the owner accepts stage 1. An earlier idea was to bake a lightmap layer for each group of lamps. **The code says most of that is
already here** [C]:

| Wanted | In the engine |
|---|---|
| Light bounced off walls, computed ahead | `Scene/BounceLight`: probes traced when the scene starts |
| A layer per lamp, so a lamp put out takes its glow with it | yes: each lamp is traced alone and `Combine` adds those that are lit |
| Figures lit by the same bounce as the walls | yes: every surface reads `FillAt` |
| Guards see the same light | yes: perception reads the same grid |
| A walking lantern adds light and moving shadows | yes, directly, with a shadow map |
| **A walking lantern's light bouncing near it** | **no**: a carried lamp's bounce is spread evenly over the whole room |
| **Bounce finer than a probe's spacing** | **no** |
| **Torch shadows that soften with distance** | **no**: `PointShadow` has one fixed softness |

So improve what is there, in this order:

1. **Finer probes in the crypt.** A smaller `Room` alone will not do: a room also cuts off its lamps at its box, and the crypt's candle
   should shine into the passages. Separate the bounce volume from the lamps' bounds, or allow more probes. Mind that the light is scaled to
   the room's average, so changing the volume changes the brightness, for guards too.
2. **Bounce for the carried lantern.** For example, cast its beam to the wall it hits and add one soft light there. The same function must
   serve `LuminanceProvider`.
3. **Softer torch shadows with distance**, as spotlights have.
4. **Baked occlusion for still masonry**: how closed in each point is, with no lamp in it, so it stays right whichever lamps burn.
   Picture only, like SSAO. Avoid darkening twice where SSAO already does.
5. **Full lightmaps per lamp only if the picture still falls short.** They need a second UV set (`Vertex` has one, the importer reads
   `TEXCOORD_0` only), an importer, shader and baking step, memory for every lamp's layer, a new bake after each change of the map,
   and an answer for the guards. The roadmap already lists them as L.

## Stage 3: reflections in the floor

Only on the owner's separate word: on 2026-12-22 he set reflections aside until after the vertical slice. The demo's standard version
has none either, only highlights of its lamps in the wet joints, which Penumbra's wet surfaces can already give. If wanted later: screen-space
(M-L) or probes baked once (M), as in the roadmap.

## Limits and acceptance

| | Limit |
|---|---|
| RTX 3060, 1080p, High | 60 fps, the project's existing goal. **Never measured on such a card.** Until then the stand-in is 23 ms of the M1 Pro's GPU at 1600 x 900, an estimate |
| M1 Pro, 1600 x 900, High | at least 30 fps: under 33 ms a frame, everywhere on the route |
| M1 Pro, Medium | today's budget in `Catacombs.jsonl` (13 ms a frame, 12 ms GPU). If the new look cannot fit, show the owner the numbers and let him choose; do not raise the limit quietly |

The catacombs now take 9.5-9.8 ms of GPU on Medium and 13.0-13.8 on High (from `VerticalSlice.md`), so about 9 ms are free on High.

Stage 1 is done when:

* the owner sees before, after and target side by side for the four views and says it is clearly closer;
* stones have visible relief at 2 m, warm and cold are both in the frame, and there is still a dark way through for the thief;
* no cracks, no sparkle and no popping while walking the drive's route;
* `Drives/Catacombs.jsonl` passes in a window on Medium and High, and the whole test suite passes;
* the playtester's `Playtest/MayorsManor/BackStairs` still gets through, 20 seeds, with any change in time or suspicion reported:
  new light changes what the guards see;
* added triangles, draws, graphics memory and file sizes are written down.

## How to work

* `AGENTS.md` rules. In particular: the picture and the guards share light (rule 5), one PR at a time, English in the repository, Polish with
  the owner, ask before merging.
* The owner's checkout was on `feature/manor-ground-floor` when this file was last updated (2026-12-24); check it again. **Finish or park that work first**, then branch from `main`. This file
  and its folder are not committed; include them in the new branch, not in that one.
* `docs/Roadmap.md` names package 5, the manor, as next. Confirm with the owner that this goes first, then record it there.
