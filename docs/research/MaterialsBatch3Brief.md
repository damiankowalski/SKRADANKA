# Brief: materials, batch 3 — the missing, grimier materials

Status: **approved by the owner** (2026-12-15), with `riverbank` added for the village by the river; `midden` is kept
and dropped if it fails; img2img later. The owner asked for it on 2026-12-14
(`Roadmap.md`, "Discussed: a grimier town, the missing materials, stained glass").

## Why

The game has 28 tiling materials, chosen in batches 1 and 2, and almost all of them are clean: even stone, fresh
plaster, sound planks, tidy cobbles. The first mission's places (`research/MissionOne.md`: the street and the tavern,
the church and the catacombs, the vineyard, the manor with its kitchen yard) are built from the asset library, so the
library first needs the dirty, poor and rotten surfaces of a medieval town. This package adds them. It is content
only: the engine does not change.

## What

Eleven new AssetGen templates (`Tools/AssetGen/prompts/<material>.json`), each with three variations, so 33 variants. The
style line (`prompts/style.txt`) and the generator stay as they are.

| Template | The three variations | Where in the mission |
|---|---|---|
| `mud` | churned wet mud with cart ruts and puddles; mud trodden with straw and hoof prints; drying, cracked mud | the street's gutters, the cart track, the vineyard path, the kitchen yard |
| `muddy_cobbles` | cobbles half sunk in mud; cobbles with filth and straw in the joints; broken cobbles with puddles in the gaps | side lanes, the tavern's yard, the gate |
| `straw` | loose straw strewn on the ground; rushes and dried herbs strewn over floorboards; an old grey thatch seen from above | the stable, the tavern's floor, roofs of poor houses and the village |
| `grimy_plaster` | plaster blackened by soot above a hearth; damp plaster with mould and salt rising from the base; lime wash peeling in sheets | the tavern, the kitchen, cellars, the poor quarter |
| `weathered_planks` | grey, silvered planks split by weather; dark wet planks with rot and fungus; old boards with flaking paint | sheds, fences, the cart, the mill and the village |
| `mossy_stone` | a rubble wall with moss and lichen; damp catacomb stone with mineral streaks; worn steps with moss in the joints | the churchyard, the catacombs, the collapsed tunnel, the vineyard walls |
| `wattle_daub` | woven hazel wattle, bare; cracked clay daub over the wattle, holes showing it; daub with straw in it, whitewashed and dirty | poor houses, the stable's walls, ruins |
| `cloth` | coarse sacking; dirty patched linen; oiled canvas with stains | sacks, the leftovers cart's cover, awnings, curtains |
| `worn_tabletop` | a tavern table: ale rings, knife cuts, grease; a scrubbed kitchen chopping board, scarred; a dark polished table stained with wine and candle wax | the tavern's tables, the kitchen, the servants' hall |
| `midden` | earth strewn with scraps, bones and straw; a wet heap of refuse with puddles; ash and broken pottery | the kitchen yard, the back of the tavern |
| `riverbank` | wet river pebbles; a muddy bank with broken reeds; stones at the waterline slimy with algae | the village by the river, the mill (added by the owner) |

Each template follows the existing ones: a `description` saying where it goes, the `prompt` with `{style}` and
`{variation}`, `roughness`, `metallic` 0 and `normal_strength`.

## How

1. On the Mac, AssetGen generates all 33 variants. A variant takes about four minutes, so the whole series runs in
   the background for about 2 hours. It runs alone, without ArtStudio or AudioGen, because they share the GPU.
2. The seam test rejects variants whose seams show. Repeating patterns (the woven wattle, rushes, thatch) fail most
   often, so I regenerate those with new seeds. I also look at every tiled 2x2 preview: a variant that repeats
   visibly (one big stain, one bone) does not go to the owner.
3. The good ones go to the texture catalog (`catalog.py add`), each with a note saying where it fits. The owner
   chooses in the asset library: accepted, change (with a note), or archived.
4. The accepted ones go to `DemoProject/Assets/Textures/<Material>` with their provenance, and onto a third sample row
   in the mood lab ("Sample wall, third batch", `SAMPLE_MATERIALS_3` in `BuildDemoProject.py`), each bay under its own
   lamp. Engine screenshots of the row go into the PR.
5. One PR. It holds the templates, the catalog entries, the chosen textures, the mood lab row and the roadmap entry.

## Estimate

**S-M**: one session of work plus about 2 hours of generation on the Mac, then a second, short session after the
owner's choice. Areas: `Tools/AssetGen/prompts`, `docs/art/textures/catalog`, `DemoProject/Assets/Textures`,
`Tools/BuildDemoProject.py` (the mood lab row). Nothing in the engine changes. Nothing is installed or downloaded:
the model is already on the Mac.

## Risks

* **Refuse does not tile well.** Bones, scraps and pottery are distinct objects, so a tiled `midden` shows the same
  bone every two metres. It can only cover small areas or be broken up with props. In the end the right tool is
  dressing (props) and decals. If its variants fail, I drop the template rather than push it.
* **Straw can look like a carpet.** A uniform, flat layer of straw reads as a rug, so the prompts ask for an uneven
  layer with the floor showing through.
* **Grime on every wall is a uniform grime.** A wall of `grimy_plaster` is dirty evenly from top to bottom, not soot
  above the hearth only. Until decals or two-material blending exist (see the roadmap entry), these materials go on
  whole surfaces where it fits: the inside of a chimney breast, a cellar wall, a stable.
* **Regular patterns** (wattle, thatch) may need two or three rounds of seeds.

## Not in this package

* **Decals and two-material blending.** These are engine packages (M each) that make grime local: soot only above a
  torch, mud only at a wall's foot. Briefed separately when the owner wants them.
* **Variations through img2img.** These would be wet, mossy and dirty versions of the materials already chosen.
  AssetGen cannot do image-to-image yet; that is a separate S package. The templates above cover the same need
  with new pictures.
* **Placing the materials in the levels.** That belongs to the mission's places (street and tavern first).

## For the owner to decide

1. **The list.** Add, remove or change materials. For example, the village by the river may want river stones or
   reeds.
2. **`midden`.** Keep it as a material, with the risk above, or leave refuse to props and decals later? I recommend
   keeping it and dropping it if it fails.
3. **img2img.** Leave it for later (recommended), or do it in this package (+S)?
