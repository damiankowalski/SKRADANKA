# Brief: the street outside the tavern

Status: **approved, 2026-12-19**. Written overnight by the agent after the image-quality package. The owner's answers
(2026-12-19): the street next; its own scene joined to the tavern by its door; night, fog, no rain falling but the
ground wet after it; concepts first, the agent to choose one and carry on (`concept_street`: a stone ground floor
under a jettied half-timbered storey, the sign on an iron arm, a wall lantern, wet cobbles, the church's tower in
the fog).

## Why this next

The first mission's order (`research/MissionOne.md`, "Order", step 5) builds the places one PR each, and the first is
"street and tavern". The tavern is done (#103) and now has the image-quality package (grime, bounce light, grading,
parallax, decals, edge smoothing). The street is the other half of that PR, and the first place outdoors: it tests the
new tools where they matter most for a thief (lantern pools, dark gutters, doorways).

## What the street is

The lane in front of the tavern where the mission starts: about 40 x 12 m, cobbled, two or three house fronts per
side, the tavern's door and sign, a well or a cart, two lanterns on arms, one lane leading off towards the church (the
next place). Night and fog; the rain has just stopped, so cobbles, roofs and sills are wet and the gutters hold
puddles. Its own scene (`Scenes/Street.pscene`), joined to the tavern by its door like the tavern today, laid out like
the Mission 1 blockout's start so it can move into the mission later.

## Proposed scope, in order (each item judged by renders before the next)

1. **The place itself** (M, content): house fronts from the architecture kit (PropGen), cobbles and mud from
   materials batch 3, the tavern's front with its door and sign, lanterns. The playtester walks it; the guard's patrol
   from the blockout stays.
2. **Dressing** (S, content): refuse, straw, broken barrels, washing across the lane, a midden; soot decals over every
   lantern and window, mud splashes at the foot of the walls (decals, new since #109), grime in the doorways (a `Room`
   for each recess where it fits).
3. **Light and air** (S, content): warmer, dimmer lanterns; chimney smoke (smoke volumes exist); the tavern's windows
   glowing out onto the cobbles (emissive windows, an existing `EmissiveTexture`); grading set for night outdoors.
4. **Wet surfaces** (S-M, engine, both backends; needed now, the owner wants the ground wet after rain): a scene-wide
   wetness (Environment) and per-material response: darker albedo, lower roughness, puddles in the low cobbles (by the
   height channel the parallax already uses), lantern light reflected in them. Not tied to the storm. Rule 5: the
   guards' backdrop darkens with it. Its own PR, before the dressing, with its cost in ms.
5. **Optional engine piece**, only if the renders ask for it (its own PR, with its cost in ms):
   * **Two-material blending** (M, both backends): mud creeping up a wall's base, moss in the cobbles' joints, painted
     by height above the floor or a mask.

## Estimate and risks

* Items 1-3: **M**, two PRs (the place; its dressing and light). Item 4 (wet surfaces): **S-M**, one PR. Item 5: M,
  only if needed.
* Frame budget: an outdoor street with fog, eight to twelve lamps and many props; measured with the windowed drive on
  the Mac like the tavern (target: within 16.6 ms at 1600 x 900 on the Mac; the Windows check stays in Polish).
* Risk: the architecture kit may lack pieces (balconies, jettied upper floors, an archway); found in step 1 and listed
  for the owner before they are made.
* Risk: CI time. The Windows debug job is close to its limit; the street's drive runs small (640 x 360) from the start.

## Questions for the owner

1. ~~The street or the church first~~: the street (2026-12-19).
2. ~~Its own scene or inside Mission1~~: its own scene, joined by the tavern's door (2026-12-19).
3. ~~Rain~~: no rain falling, the ground wet after it; night and fog (2026-12-19).
4. ~~Any picture to follow~~: four concepts, the agent chose `concept_street` (2026-12-19).

## Package 4: the crypt's look (2026-12-28)

Against the concept art the fog was brown and washed the lane flat, the walls were one regular sheet of stone, the tavern's
window a pale panel, the church a see-through box. The plan, the doors, the watchman's round, the dressing's rules and what
stops the thief stay; what is drawn is new.

* **Stone** (PropGen `street_stone`, Blender): one model a house, two bays wide: rubble with real relief in three stones, so
  neighbours differ; dressed quoins, door frames, leaded windows (the tavern's lit), oak braces under the jetty. The front
  and the churchyard's wall in the north, a barred gate under merlons in the south, kerbstones, chimneys, the church's tower
  with buttresses, belfry and pinnacles.
* **Cloth** (`street_cloth`): the bunting and the washing, one model each instead of some 50 boxes.
* **Light** (`NightStreetAfterRain`): cold thin fog that takes less lamplight (0.14 instead of 0.35), cold shadows; the moon
  high behind the church, so the wet cobbles glitter towards whoever looks up the lane; lanterns, the tavern's window and
  the watchman's lantern a deeper orange. Smaller cobbles.
* **Cost** (M1 Pro, `Drives/Street.jsonl`, before -> after): Medium GPU 9.7 -> 10.1 ms, 606 -> 711 draws; High GPU 14.3 ->
  15.4 ms, 626 -> 731 draws. The limits stay (Medium 14 ms, High 23 ms, 900 draws).
* **For the thief**: nobody hunts him here. The lane is a little lighter: on a grid of 160 points the light gem's mean goes
  from 0.46 to 0.54; its darkest corners stay (under 0.1 on 5 points, 4 before).
