# The tavern: the first showcase place

Status: **approved by the owner** (2026-12-16). Estimate: L in all, three PRs one after another, each M. The concept
art is chosen: `Textures/Pictures/concept_tavern.png` (ArtStudio f01a, edited for a plumper barmaid and a huge keg).

## The owner's request (2026-12-15)

A single-storey tavern, nothing odd: the player reaches only the main hall, not behind the bar or the back rooms.
Behind the bar a stout barmaid (or barman). Night: candles on the tables, torches on the walls. A few customers seated
at tables. Tavern music in the background. The best textures and techniques, to show the best a place can look in
this engine. Concept art of it for a loading screen. Free to add what fits the world: steampunk machinery in a corner,
a stove, a steam cooler, a big keg with a beer tap.

## What the engine has today and what it lacks

| Need | Today | Work |
|---|---|---|
| Walls, floor, beams, roof | PropGen's architecture kit, 54 tiling materials (batch 3: grimy plaster, worn tabletops, straw, weathered planks) | content |
| Candles and torches | `FlameComponent` + flickering `PointLight`, rooms (`Room`, `SkyLight`), shadow layers, light culling | content |
| Smoke, steam, haze | smoke volumes, volumetric fog with froxels | content |
| Seated customers | Quaternius `Sitting_Idle`, `Idle_Talking`, `Idle_FoldArms`; nine face shapes; colourings | content |
| A stout barmaid | no body shapes: the faces' shape keys stop at the neck | **S-M**: a `Body_Stout` shape key in `ImportCharacters.py` (Blender, already installed) |
| Bar, kegs and tap, mugs, steam machinery | PropGen has barrels, tables, benches, shelves, bottles, tableware | **M**: new PropGen families (bar counter, keg on a cradle with a tap, tankards, wall torch, a brass-and-iron brewing still with pipes and gauges, a stove) |
| Tavern music | AudioGen does effects and ambience (package A); music is package B, not started | **S trial**: Stable Audio 3 Medium (already on the Mac, no download) asked for a loop; if it is poor, package B's brief |
| Murmur, fire, mugs | AudioGen A, the fire loop exists | content |
| The player kept in the hall | invisible collision across the bar's gap | content |
| Grime where walls meet the floor | no decals yet (Roadmap: "a grimier look", item 2) | dressing only here; decals stay their own package |

## Plan, one PR at a time

1. **Concept art and the barmaid** (S-M), one PR. The concept art (done) is the target for the scene and the
   loading-screen picture. The barmaid: `Body_Stout` (belly, hips, upper arms, a fuller neck) on `Female.glb` and `Male.glb`,
   made in `ImportCharacters.py` like the faces; `MeshComponent.Shapes` already blends it. Test: the shape exists
   and the skinned bounds widen. Shown in the character lab.
2. **The tavern's props** (M): the PropGen families above, three LODs each, in the prop lab, Tools.PropGen tests.
3. **The tavern** (M): `Scenes/Tavern.pscene` from `BuildDemoProject.py`: hall about 12 x 9 m under beams, a bar
   along one wall with the barmaid behind it, a hearth, 5-6 tables with candles, torches in iron sconces, 4-6
   seated customers (faces, colourings, idle clips), the steam corner (still, pipes, gauges, a little steam), straw on
   the floor by the door; music and ambience in the room; the player's start by the door. Tests: the scene loads,
   lights and flames count, the player cannot pass the bar. A drive (`Drives/Tavern.jsonl`): walk the hall, look at
   the bar, the tables, the machinery; run windowed on the Mac before the owner plays it. Screenshots for the PR.

## Not in this package

The street outside, townsfolk reacting to the thief, guards in the tavern, decals, wet surfaces, customers drinking
(no drinking clip: they sit, talk and fold their arms), music package B beyond the trial.

## Risks

* A stout body from a shape key on a rigged mesh can bend badly at the joints; checked in the character lab at
  every clip the barmaid uses.
* Many candles in one room: light culling (#92) and room-bounded lights (#91) carry it; measured with `--perf-out`.
* Stable Audio's music may be weak; then the tavern ships with ambience only and music waits for package B.

## Package 4: the crypt's look (2026-12-28)

Against the concept art the hall was lit alike everywhere: seven equal torches, flat boxes for walls, a window like a
blue panel. The places, the customers, the door and what stops the thief stay; what is drawn is new.

* **Stone** (PropGen `taproom_stone`, Blender): walls with real relief from the floor to the beams, two leaded windows let
  into them, a hearth of single dressed blocks under a tapering breast, a pot over the fire.
* **Timber** (PropGen `taproom`): a floor of single boards, great beams on corbels with knee braces, joists, an oak mantel;
  behind the bar a dresser full of crockery (one model instead of a shelf and twelve), hams, onions and herbs on poles.
* **Light**: three torches instead of seven, the hearth a little stronger, candles that light what stands beside them
  (`SourceRadius`), two candles by the still; the moon through the south window onto the boards. Less bounce light (0.22),
  more grime, a `LookVolume` as in the crypt.
* **Cost** (M1 Pro, `Drives/Tavern.jsonl`, before -> after): Medium GPU 13.0 -> 12.6 ms, 881 -> 860 draws; High GPU 19.4 ->
  18.8 ms, 1153 -> 938 draws. The limits stay. Over ten views on High the GPU's worst is 17.2 ms (19.0 before).
* **For the thief**: nobody hunts him here, and the hall is still no hiding place: on a grid of 130 points the light gem is
  never under 0.25, before or after; under 0.5 on 5% of them (none before).
