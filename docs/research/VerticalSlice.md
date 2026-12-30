# The vertical slice

Status: **approved by the owner on 2026-12-22** ("akceptuje plan"). The first mission (`MissionOne.md`) made shorter, so
that a player can go through one stretch of the finished game from the menu to the summary: every place on the way with
its final look, the mechanics it needs, its sound. The full mission (the city, the church, the vineyard, the manor's
other rooms) follows it.

**Tavern -> street -> catacombs -> the mayor's manor -> away in the leftovers cart.**

## Packages, one PR each, in this order

| # | Package | Size | State |
|---|---|---|---|
| 1 | The finished tavern and street in the mission, the shorter route | M | done |
| 2 | The leftovers cart: hiding in it, the bell, a guard who hauls it out, the ending; keys | M | done |
| 3 | Checkpoints | S-M | done |
| 4 | The catacombs' final look | M | done |
| 5 | The manor's kitchen, dining hall, hall and yard | M | done |
| 6 | The library, the first floor's corridor and the story's end (6a, M); the first floor's other rooms (6b, S-M) | M+S-M | done |
| 7 | Sound, and music that follows the danger (the owner judges it) | S-M | |
| 8 | Polish: playtester series, the frame budget on Windows, the menu, the debugging HUD hidden | S-M | |

* **Story**: the last entry in the mayor's ledger is the thief's own client (package 6a, below).
* **Weapons**: no new ones; the crossbow's five bolts, the blackjack and the lockpicks are enough for the slice.
* **Models**: Kimodo is the fallback, not a step (the owner, 2026-12-23): package 2 was made without it, and it is tried
  only if the guard's pushing does not satisfy, or to liven up the manor's people. Voices after package 6 (`AITools.md`). Each download is
  asked for separately.
* **Set aside until after the slice**: occlusion culling and reflections in puddles (roadmap 17e), level layouts proposed
  by a script (M: it varies patrols, lamps and loot, the bot plays each; needs a generator of scene variants and the
  playtester's maps from above; some routes kept out of the search to check the result; the owner decides).

## Package 1: three scenes, one mission

The mission is `Scripts/Missions/Leftovers.lua`, the first in the menu. Its places are scenes of their own, because each
has its own environment (light, fog, grading) and frame budget:

| Scene | What it is | Leads on by |
|---|---|---|
| `Tavern.pscene` | the finished tavern; the start | its door |
| `Street.pscene` | the finished street, neutral ground | the sexton's door at the north end: an iron cross, a red votive lamp and candles mark it, his notice beside it hints at the tunnel |
| `MayorsManor.pscene` | the blockout's catacombs and manor in grey boxes; the tunnel comes up in the garden, 12 m from the garden door | the leftovers cart (package 2), or back into the tunnel |

The tavern and the street stay places of their own too: without the mission chosen in the menu they have no objectives,
and the sexton's door is shut. How the mission travels between scenes: `docs/Missions.md`, "A mission over several
scenes". A caught thief starts again at the start of the scene he is in, with what he had when he came there.

The blockout (`Mission1.pscene`) stays as it was, for the full mission, its tests and the stress test; it is no longer in
the menu.

Playtest (`Playtest/MayorsManor/BackStairs`, 20 seeds, M1 Pro, release): 20/20 through unseen, 4:15 from the crypt's door
back into the tunnel (the blockout's whole route: 9:27). The closest call: the maid registers the thief (B 1.8, no
reaction) while he takes the ledger. The bot does not play the tavern and the street: nobody there is against him; the
drive `Drives/Slice.jsonl` goes from the menu through both down to the crypt and looks at the garden.

## Package 2: the way out in the leftovers cart

The design is the owner's (`MissionOne.md`, "The way out"); all of it is in `MayorsManor.pscene`, the blockout keeps grey
boxes that do nothing.

* **The cart** (`Scripts/World/Cart.lua`, PropGen's `cart`): F hides the thief under the scraps once he has the ledger and
  the loot, else he is told what is missing. In it he has no silhouette and no body: nobody sees, hears or touches him.
  Whoever has made him out as he climbs in (`ai.visibility`, stimulus 1 or more) comes and pulls him out. F climbs out.
* **The bell** (`Scripts/World/CartBell.lua`): no alarm and no noise the guards look into. After 7 seconds (the way from
  the bell to the cart) the nearest calm guard goes there.
* **The haul** (`Scripts/AI/Haul.lua`, a chore like the lamps): he takes the shafts and pushes the cart along
  `CartRoute1`-`4`. Anything alarming makes him let go; the cart stands where he left it until someone is calm again. With
  the thief in it the gate opens and the picture fades; empty, it is left at the shut gate. No guard left: nobody comes,
  and the tunnel lets him out as before.
* **His motion**: the legs of `Walk` under the arms of `Walk_Carry`; the cart's shafts were built to where those hands
  are. The library's own `Push_Loop` holds the hands at 1.8 m once the legs are another clip's, and its steps are a crawl
  (0.26 m/s).
* **Keys**: the gardener's key on the crypt's sarcophagus opens the garden door, the bedroom key on the upstairs guard's
  belt the mayor's bedroom; both locks can still be picked.
* **Checked by** `Drives/LeftoversCart.jsonl` and the playtester's `Playtest/MayorsManor/LeftoversCart` and `BackStairs`.

## Package 3: checkpoints

Four places a caught thief starts again from: the crypt's door (the scene's start, as before), the garden, inside the house
by whichever door, and the ledger (the owner's yes, 2026-12-23: without it a mistake on the way out costs the whole
first floor). How they work and what they keep: `docs/Missions.md`, "Checkpoints".

* Nothing is saved while anybody is alert; the calm guards go on from where they were, the fallen stay where they lay.
* The failure's screen: Enter for the last checkpoint, R for the whole mission again.
* In memory only; saving to disk and anywhere stays for later.
* **Checked by** `Drives/Checkpoints.jsonl` (caught by the hall guard, back in the dining room, then over again) and tests
  that take the snapshot again after the return and compare the two. The playtester's routes are unchanged: 20/20 and 20/20.

## Package 4: the catacombs' final look

The blockout's plan, ways, watchman, loot and checkpoints stay; what is seen is new, all of it made by PropGen's scripts
(families `catacomb`, `bones`, `tomb`, `tunnel`; nothing downloaded).

* **The crypt**: vaults on four columns, a carved sarcophagus with the gardener's key. **The passages**: low barrel
  vaults, dressed arches, niches of skulls and bones, moss further from the stairs. **The ossuary**: walls of bones,
  shelves of skulls, the silver reliquary between two votive lights. **The collapsed tunnel**: raw rock, pit props, one
  broken, rubble, roots, a lantern somebody left, the moon on the steps up to the garden.
* **Drawn and solid agree.** The floor and walls still collide as the plan's boxes, with the masonry's mean colour for the
  guards' eyes; the vaults, arches and niches collide as their own middle level of detail (`CatacombVault_*`, not drawn).
  Without it the camera rose through the vaults.
* **Light**: every light burns on something (candles, votives, the lantern), dark stretches between them; the moon at the
  tunnel's mouth is the only one that does not.
* **The key and the ring** have a hand's width to aim at, not their two centimetres.
* **Checked by** `Drives/Catacombs.jsonl` (with the frame budget), `MissionOneTests` and the playtester: both routes 20/20,
  in the same times as before.
* **Cost** on the owner's M1 Pro, windowed at 1600 x 900: about 1 ms of GPU more on Medium (8.3-8.7 to
  9.5-9.8 ms) and 1.4 ms on High (10.9-12.6 to 13.0-13.8 of the 23 ms the target card has).

### The crypt again: a trial of a richer picture (stage 1 of `../Grafika-krypta.md`)

A trial on one room, the crypt and the north passage seen from it; the owner decides from it whether more places get the
same. The plan, the ways, the collision and the watchman's route are as they were.

* **Light**: the candles burn warmer (`CRYPT_FLAME`), a second group stands by a skull on the sarcophagus, and the passage
  gets a cold light with a visible source, the moon through a grating in its vault (PropGen's `grating`). The watchman's
  lantern there is warmer, as bright to a guard's eyes. Low mist in the crypt, thinner in the passage; damp on the floor.
  The sky's share down there is halved (`CATACOMB_SKY`), in **all** the catacombs: they are one room to the light.
* **Hiding**: guards see by the same light. The first, brighter candles on the sarcophagus took the crypt's dark away
  (the light gem 0.5 where it had been 0), so they were dimmed: the west wall and the corner behind the sarcophagus are
  dark again, the middle is lighter than it was (about 0.4, before 0.2). `MissionOneTests` holds the dark places.
  The grating hung over the passage's dark first metres at first; the owner had it moved 4 m in, to the candle there, and
  dimmed (2026-12-25): the first 3 m are dark (under 0.1), past them it is lighter than it was (0.35 to 0.75).
* **Relief**: PropGen's `masonry` draws the crypt, the passage, the columns and the sarcophagus with stones standing out of
  their joints: 2 to 3 cm of real geometry from the textures' own height maps, always into the wall. The walls collide as
  the same plain boxes and the vaults as `catacomb_crypt`'s LOD1.
* **Tried and left out**: parallax mapping (next to no change to be seen: the outlines and corners stay flat, and it needs a change in the
  engine); 94,000 triangles for the crypt instead of 20,000 (3.5 ms on Medium, over the budget, the same picture).
* **Cost** (M1 Pro, windowed at 1600 x 900, `Drives/Catacombs.jsonl` in the crypt, GPU): Medium 10.1 to 10.5-11.1 of its 12 ms, High
  14.2 to 15.1 of 23 ms, the light and the relief about half each. Medium has little left there.
* **Compared by** `Drives/CryptViews.jsonl`: the same fixed views before and after a change (run by hand, not in CTest).

### The crypt, stage 1b: wet joints, near light, deeper stone

The owner's word on stage 1 (2026-12-25): the candles are not given back by anything, and the stones stand out too little.

* **Glints**: water stands in the floor's joints (`CryptJoints`, `PassageJoints`: a decal's `Puddles`). There are no true
  reflections: what glints are the lamps' highlights and a little of the sky map.
* **Near light**: the crypt's flames have a `SourceRadius` of 0.35 m, so what stands by them is far brighter than the wall
  behind. The wax glows (PropGen's `burning`, the picture's only), and a third group burns on the floor by a column.
  The watchman's lantern is an eighth brighter there.
* **Look**: `CryptLook` (a `LookVolume`) has more contrast, a vignette and deeper creases; the crypt's mist is half as dense.
* **Relief**: 3 to 5 cm instead of 2 to 3; the shading follows it more (`SHADE` 0.6). A skull and a bone to be seen
  closely, fallen stones and bones along the walls that stop nobody.
* **Hiding**: the light gem on a grid of the crypt: the dark west side is as dark (0.00 to 0.24), the lit north-east corner is lighter
  (0.66 to 0.81 at most). The passage did not change.
* **Cost** (M1 Pro, windowed at 1600 x 900, GPU in the crypt, `Drives/Catacombs.jsonl`): Medium 11.6 of its 12 ms, High 16.3
  of 23 ms. Medium is full: the next thing there has to replace something.
  The floor's candle casts its shadow from High up only.
* **After the owner's walk** (2026-12-25): the look no longer switches on at the crypt's door, it comes in over the three
  metres before it. The candles on the sarcophagus stand by the column; a small second grating (`CryptEastGrating`) puts a
  cold edge on the eastern columns. The light gem there, by the way in, rose by up to 0.15 (0.44 to 0.59; the south-east
  corner 0.21 to 0.29); the west side stays the dark one (0.17 at most by its wall). Medium 11.1 ms in the crypt.
  The passages stay as dark as they were: the owner lost his way in one, found it realistic and wants it kept for now.

## Package 5: the manor's ground floor and yard

The blockout's rooms, doors, patrols, loot and checkpoints stay; the house is drawn over them by PropGen's scripts
(families `manor`, `furnishing`, `garden`, `food`, `loot`; nothing downloaded). The plan is one table, `manor.py`'s, read
by the level and by the models.

* **The dining hall** after the feast: the long table with what was left on it, a sideboard, oak panelling, paintings.
  **The kitchen**: the hearth and its fire, the work table, shelves of crockery, casks and sacks, a tiled floor.
  **The hall**: flagstones, a red carpet, a ring of candles, the mayor's portrait, the great stairs with their rail.
  **The yard and garden**: muddy cobbles, hedges, the fountain, stone walls, an oak gate, shutters and ivy on the fronts.
  The drawing room, bathroom and cloakroom have a few pieces; the first floor had plain walls and floors until package 6.
* **Drawn and solid agree**: the plan's boxes stay as the collision and as what the guards' eyes meet, each side of a wall
  with the mean colour of what is drawn on it. What lies on the tables has no collision: it must not take the thief's hand
  from the silver.
* **Light**: bounce light in every ground-floor room, warmer and stronger lamps, each burning on something.
  The candles cannot be put out yet.
* **What changed for play.** The carpet is quiet underfoot. The great stairs' rail stops the thief. The scullion stands
  70 cm nearer the hearth, so he walks round the table on the fire's side, both ways.
  **The ground floor is riskier**: lit walls show a dark figure. From the same spots a guard's stimulus in the hall is
  1.7-4.5 times the blockout's; at the feast table it reaches 2.6 against the sideboard's candles (0.1), and in the drawing
  room and the kitchen's far side, black before, 0.4-1.6 (from 1 on he registers the thief). The garden is as it
  was, the yard by the house up to 1.8 times, the first floor no worse.
* **The playtester**, 20 seeds a route: 19/20 on both (20/20 before). In the one lost seed the maid sees him on his way to
  the library, where she had come as close to it in the blockout. The runs take 8:36 and 8:21 (5:23 and 5:12): the hall
  guard and the maid walk round the furniture, fall a few seconds out of the old step, and the bot waits upstairs for the
  next gap. It now waits for the maid too, and passes by the hearth.
* **Checked by** `Drives/Manor.jsonl` (with the frame budget) and `MissionOneTests`.
* **Cost** on the owner's M1 Pro, windowed at 1600 x 900: Medium's GPU goes from 7.1-10.4 to 7.9-11.6 ms (0.7-2.9 more a
  view), the frame at most 11.7 of the 16.7 that 60 a second leave; High 11.4-16.7 of the 23 ms the target card has. 370-1440
  draws, 170-670 before: rooms behind walls are drawn too, also from the crypt and the tunnel below (890-1020).

## Cover by the garden door, and the street's fronts (two repairs before package 6)

* **The garden's guard** (`TerraceWatch`) roused himself in 17 of the playtester's 20 runs on the back stairs route, always
  as the thief came out by the garden door. Two reasons: nothing to hide behind between the vines and the house, and a
  bot that came out just as the guard turned back at the south end of his beat, 18 m away.
* **Cover**: two low walls (`GARDEN_WALLS` in `BuildDemoProject.py`), one at the vines' end, one by the door, 1.25 m under
  their coping, on both sides of his beat. Measured with the guard 6 to 14 m south of the door, his face to it: a
  crouching thief at the door or at the vines' end is out of his sight (before: a stimulus of up to 0.94 there, 1 is what
  he registers); standing he shows his head and shoulders. The guard's own path, 1.8 m wide, stays open: 1.18 on it, as before.
  The light gem is the same everywhere: no lamp moved.
* **The bot** waits inside the door until the guard has just gone by (`wait_for` with `within`, `docs/Playtest.md`), as a
  careful player does. 20 seeds a route: 19/20 on both, as before; the garden's guard rouses himself in none of the runs that
  got away. The lost seed is the maid at the library, as before (package 6a). The back stairs route takes 9:13 (8:37 before),
  the wait for the guard.
* **The street**: the ground floors' window walls were 2 m wide in 4 m bays, so a metre on each side showed the plain dark
  body of the house behind. `wall_rubble_window` is a whole bay now; `MissionTests` checks that the fronts have no gap.
* **Cost** (M1 Pro, windowed at 1600 x 900, GPU): the garden 9.4-9.8 ms on Medium, within 0.1 ms of before, and
  12.3-13.7 on High, no dearer than before; the street 7.0-8.1 and 10.4-12.1.

## Package 6a: the library, the first floor's corridor and the story's end

The blockout's rooms, doors, patrols and loot stay, as in package 5. New models: PropGen's family `library`, a library chair,
a sconce with two candles, the open ledger. The other first-floor rooms are package 6b.

* **The library**: oak panelling, seven cases of books with a ladder, the mayor's desk and its shaded lamp on a blue carpet, a
  wing chair and candles by the window, a globe, a reading desk, moonlight behind velvet curtains.
  **The corridor**: ochre paper over panelling, a red runner, the family's portraits, candles by the bedroom's door.
  Between its two lanterns it stays dark.
* **The story's end.** The ledger lies open on the desk: F holds it up, A and D turn its three openings, F takes it, Esc leaves
  it. Its last entry is Councillor Hern, who seals his letters with a heron; so did the thief's client (the briefing, and the
  letter beside the ledger). After the escape a picture and a few lines end the story before the summary, told one way to a thief
  who read the last page and another to one who did not (`docs/Missions.md`, "Things to read" and `ending`).
* **What changed for play.** The runner and the library's carpet are quiet underfoot. A chest-high draught screen inside the
  library's door hides a crouching thief at the desk from the corridor. There is no candle by that door: whoever looks along the
  corridor would see the thief against a lit wall.
  Tried and dropped: a shorter round for the maid. It put the whole house out of step, and the bot failed at the cart.
* **Light**: the candles on the bookcases hang above the thief's head, so they show the books and leave the floor its shadows.
  Bounce light is 0.14 there (dark oak and books); 0.3 left no dark corner. The light gem on a grid, the
  floor under 0.25: the library 55 % before, 53 % after; the corridor 56 % and 50 %.
* **The playtester**, 20 seeds a route: 20/20 on both (19/20 before; the lost seed was the maid at the library). She still comes
  close to seeing him at that door (a stimulus of up to 1.2, 1.35-1.48 before), without an alarm in any run. The bot glances at the
  open ledger and takes it.
* **Checked by** `Drives/Library.jsonl` (with the frame budget) and `MissionOneTests` (the pages, the letter, both endings).
* **Cost** (M1 Pro, windowed at 1600 x 900, GPU): Medium 8.8-10.8 ms before, 9.5-11.6 after; High 12.7-15.2 before, 13.4-16.0
  after. Up to 1693 draws of the budget's 1700, looking west along the corridor on High (rooms behind walls are still
  drawn); the owner raised the manor's limit to 2100 for package 6b.

## Package 6b: the mayor's bedroom and the first floor's other rooms

The rooms, doors and patrols stay. New models: PropGen's family `chamber` (a four-poster, a dressing table with a mirror, a
washstand, a clothes horse with washing) and a small fireplace burnt down to embers; no Blender needed.

* **The mayor's bedroom**: sage paper over oak panelling, the four-poster with its quilt thrown back, a candle on the
  nightstand, embers, a dressing table, and two chairs with a bottle by the window that is lit from the garden. A draught
  screen stands between the table and the bed: cover on the way across.
  **The maids' room**: two beds, a candle between them, washing on a clothes horse to hide behind. **The guest's**: moonlight
  only; whoever slept there has left his chest and coat. **The bathroom**: tiled to the shoulder, a copper bath, a candle.
* **What changed for play.** The jewel box stood on the wardrobe, where its edge kept every hand off it from the floor; it is
  under the dressing table's mirror now. The bedroom's carpets are quiet underfoot.
* **Light**: the rooms were nearly black (two had no light at all). The floor under a light gem of 0.25: the bedroom 88 %
  before, 49 % after; the maids' room 71 % and 54 %; the guest's 100 % and 54 %; the bathroom 100 % and 55 %; the library and
  the corridor unchanged. The bedroom is dark from its doors to three metres in. The gem on a grid needs ten frames a
  point (with three it shows the point before), and `--no-render` does the whole floor in five seconds.
* **The playtester**, 20 seeds a route: 20/20 on both, nobody detected. The maid by the library's door as before (a stimulus
  of up to 1.2).
* **Not drawn from below**: the engine draws what stands behind ground and walls, and with the new furniture the tunnel
  went from 1215 draws to 1318 of its 1300. The first floor's furniture now stands under one entity (`UpperFurniture`,
  `Scripts/UnseenBelow.lua`) that hides it while the thief is below -3.5 m; its collision stays. The tunnel is at 1073, the
  crypt at 992 (1063 before the package). The same can win draws for the ground floor in package 5.
* **Checked by** `Drives/Bedroom.jsonl` (with the frame budget) and `MissionOneTests` (the ways through the rooms, the ring
  and the jewel box in reach).
* **Cost**: up to about 1900 draws of 2100 on High, looking west along the corridor; the other views 590-1800. Only the
  embers cast new shadows, from High up. The frame times are in the package's pull request.

## The ground floor again: the crypt's look (roadmap, "The crypt's look everywhere", step 5)

Rooms, doors, patrols, loot and collision stay; what is drawn over them is new. Two new families: `manor_stone` (walls with
real relief, built in Blender) and `manor_oak` (joinery), both on `manor.py`'s plan.

* **The hall**: dressed stone in relief, darker than before; beams and single boards overhead; moonlight before the
  great stairs. **The kitchen**: smoked rubble, joists, a wet floor that catches the fire.
  **The dining hall**: raised oak panels, wide floorboards, and on the table a linen cloth that hangs in folds over the
  table's own boarded body (the white block is gone; what is solid has not changed).
  **The drawing room**: wainscot, candles on the cabinet. **The bathroom, the cloakroom, the servants' stairs**: old damp plaster, tiles
  to the shoulder round the bath, moonlight in the two that had none.
* **Light**: warmer candles whose light reaches less far, one window of moonlight a room, and a look of its own for the ground floor
  (`GroundFloorLook`). The guards see by the same lights and the new surfaces' mean colours (`MANOR_ALBEDO`).
* **Hiding.** The floor under a light gem of 0.25, before and after: the dining hall 4 % and 10 %, the hall 12 % and 15 %, the kitchen
  16 % and 16 %, the drawing room 29 % and 21 %, the cloakroom 100 % and 57 % (it was black). `MissionOneTests` holds
  the darkest corners dark.
* **The playtester**, 20 seeds a route: 20/20 on both, nobody detected, the same times. Closest calls: the watch at the garden
  door 0.92 (1.02 before), the maid at the library 1.11 (1.19), the hall guard on the servants' stairs 0.99 (1.22). The dining hall's moonlight stands
  at the far window for the first: beside the door it raised his to 1.22.
* **Not drawn from below**: the ground floor's furniture hides like the first floor's (`GroundFurniture`).
* **Cost** (M1 Pro, windowed at 1600 x 900, GPU, over 18 views): Medium 8.3-12.6 ms before, 7.8-12.4 after; High 10.6-19.7
  before, 10.7-18.8 after; up to 1807 draws of the 2100 (1790 before).

## The garden and the yard again: the crypt's look (roadmap, "The crypt's look everywhere", step 5)

Paths, patrols, cover and collision stay; what is drawn over them is new. One new family, `manor_grounds` (Blender, on
`manor.py`'s plan).

* **The house**: the ground storey in relief stone under the old plaster, a plinth course, corner stones laid one by one.
  **The grounds' walls**: mossy rubble in relief, a pier every five metres, a coping of single stones; the gate's piers, the
  low walls by the garden door and the ruined well house match.
* **The vines and hedges**: smaller, folded leaves that grow over the top wire (it was a bare green plank from above).
* **Light**: the moon stands over the vineyard (0.2; 0.08 from the other side before), so the front the thief comes towards is no
  longer black and every row of vines throws a shadow. Rainwater stands round the fountain, by the pipes and before the garden door.
* **Hiding.** Under a light gem of 0.25, before and after: the garden 99 % and 98 %, the yard 77 % and 73 %. The open garden is
  no longer pitch dark, though (mean 0.02 and 0.14): under 0.1 lie 18 % of it (97 % before) and 16 % of the yard (65 %).
  `MissionOneTests` holds the shadows darker than the open ground.
* **The playtester**, 20 seeds a route: 20/20 on both, nobody detected, the same times. Closest calls: the watch at the garden
  door 1.01 (0.92 before, 1.02 before the ground floor's pass), the others unchanged.
* **Cost** (M1 Pro, windowed at 1600 x 900, GPU, five views, before and after): Medium 7.8-12.2 and 9.0-13.0 ms (limit 14), High
  10.7-18.0 and 12.4-19.7 (limit 23); up to 1890 draws of the 2100. The fronts' relief is thinned to 300 triangles a metre.

## The rest of the catacombs again: the crypt's look (roadmap, "The crypt's look everywhere", step 5)

Ways, the watchman, loot, collision and the dark between the candles stay; what is drawn is new.

* **Stone**: every passage, the way in, the ossuary and the tunnel are drawn by `masonry` with real relief, as the crypt was.
  What is solid is still `catacomb`'s plain shape. The vaults now start from the walls with the walls' own stones: a thin dark line ran
  along the springing before, in the north passage too.
* **The ossuary**: its walls are skulls and bones standing up to 7 cm out of the dark between them; the shelves and the ring's niche hold
  rounder, stained skulls, none set the same way (family `ossuary`).
* **The tunnel**: cracked rock instead of a stretched picture on a coarse mesh, single worn steps.
* **The lantern** was a flat white rectangle. Its horn panes are brightest before the flame and duller towards the frame, with
  bars across them. It is the one lantern model of the game, so the watch carries it too.
* **Light**: the candles and the lantern have the crypt's warmer colour and near light, as bright to a guard as before; water
  stands in the floor's joints by them. The crypt's `LookVolume` stays the crypt's: more contrast would blacken the passages.
* **Hiding.** Under a light gem of 0.25, before and after: the north passage 38 % and 38 %, the ossuary 7 % and 7 %, the link 5 % and 5 %, the
  long passage 78 % and 78 %, the east passage 50 % and 50 %, the tunnel 0 % and 0 %. `MissionOneTests` holds the long passage dark.
* **The playtester**, 20 seeds a route: 20/20 on both, nobody detected, the same times. Closest calls: the crypt's watchman at the way
  down into the tunnel 1.10 (1.16 before), the others unchanged.
* **Cost** (M1 Pro, windowed at 1600 x 900, the drive's three places, GPU before and after): Medium the crypt 12.1-12.3 and 9.9 ms,
  the ossuary 10.2 and 9.3, the tunnel 12.3 and 10.3 (limit 12); High 13.5, 12.7 and 14.4 after (limit 23). Draws: the crypt 975
  and 784, the ossuary 304 and 159, the tunnel 1006 and 784. The relief itself added 0.3-1.5 ms; what pays for it is
  `CatacombsSunless` (a `SunlessVolume`): the moon's shadow maps, with the whole manor drawn into them, are left out under the ground.
  It ends 5 m before the tunnel's mouth, where the manor's moonlit wall comes into view: those last metres cost about 13 ms on Medium
  (the garden they lead to may cost 14).
