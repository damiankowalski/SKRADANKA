# PropGen: procedural props

Builds the props the world is furnished with (crates, barrels, chests, tables, chairs, stools, benches, shelves,
wine racks, plank doors, pottery, buckets, candlesticks, books and bookcases, tableware, bottles, candles, cutlery,
baskets, tools, beds, cloth, sacks, curtains) and the architecture kit (walls with doorways and windows,
timber, stairs, floors, roof pieces, arches, vaults, columns, fences) from scripts: one Python file per family of objects, with parameters per variant. The
scripts are the source; the generated `.glb` files and their provenance are committed, like the demo's scenes. Agents:
`.claude/skills/penumbra-generate-props`. Why this way: `docs/research/MissionOne.md`, "Filling the world with 3D
objects".

```sh
python3 Tools/PropGen/generate.py                  # every family; then the checks
python3 Tools/PropGen/generate.py crate barrel      # some families
python3 Tools/PropGen/generate.py --check           # only the checks
PenumbraEditor --headless --exec docs/art/props/PropLab.jsonl --project DemoProject   # engine screenshots
python3 Tools/PropGen/thumbnails.py                 # then the .jsonl it writes: one thumbnail per prop
PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl --project DemoProject
```

The thumbnails feed the asset library (`Tools/AssetLibrary`), where the owner accepts, archives or asks for
changes. Each prop is shot alone in a studio the commands set up far from the prop lab (a stone floor, a key and a
fill light scaled to its size), so no wall or neighbour stands in front of it.

Python's standard library only: no packages, nothing to install; it runs on the Mac and on Windows. The families built
in Blender (arch, vault, column, basket, bed, cloth, sack, curtain, masonry, taproom_stone, street_stone, manor_stone, duel_stone, duel_house_stone,
manor_grounds, street_cloth: "Blender" below) need Blender 4.5 LTS to be regenerated; without it they are skipped
and their committed files checked.

## What lives where

| What | Where | In git |
|---|---|---|
| The kit: `propgen/mesh.py` (parts, UVs, LODs), `propgen/glb.py` (writer, reader), `propgen/check.py` | `Tools/PropGen/` | yes |
| Curved shapes without Blender: `propgen/shape.py` (free faces, solids carved from a distance function: skulls, rock). A family that uses it names it in `KIT`, so its sources' hash covers it | `Tools/PropGen/` | yes |
| The Blender half: `propgen/blender.py` (finds and runs Blender), `propgen/blender_kit.py` (runs inside it) | `Tools/PropGen/` | yes |
| Families: `families/<family>.py` (`FAMILY`, `BUDGET`, `VARIANTS`, `build`) | `Tools/PropGen/families/` | yes |
| The facade dressing kit: `propgen/facade.py` (what dresses a row of fronts, and where; "Dressing house fronts") | `Tools/PropGen/` | yes |
| Budgets, LOD ratios, the materials (texture sheets) | `Tools/PropGen/config.json` | yes |
| Props: `<family>_<variant>.glb` (LOD0), `_lod1.glb`, `_lod2.glb`, `.json` (provenance) | `DemoProject/Assets/Models/Props/<family>/` | yes, generated |
| The prop lab: every family under the game's light | `Scenes/PropLab.pscene` (`Tools/BuildDemoProject.py`) | yes, generated |
| Engine screenshots for review | `docs/art/props/` (`PropLab.jsonl`) | yes |

## How a prop is made

* **Parts**: boxes (`Prop.box`: a board, a leg, a strap; turned by Euler degrees), solids of revolution
  (`Prop.lathe`: a barrel's staves, its heads and hoops) and extruded convex polygons (`Prop.prism`: a gable), in metres, Y up, with the pivot at the middle of the base.
  Boards are flat-shaded; thrown pottery is shaded round (`smooth=True`), or it reads as faceted "low poly".
* **Open vessels** (buckets, the washtub, pottery) are open at the top with a wall of real thickness: an inner
  wall (`inside=True`, faces turned towards the axis, its floor facing up) and the rim's top. Only outer faces are
  drawn, so a vessel without its inside shows the far half of its wall missing.
* **Materials** are the generated texture sheets in `Assets/Textures` (config.json `materials`: oak boards, tarred
  boards, polished ebony, rusted iron, light and dark stone, lime plaster, dressed stone, flags, cobbles, tiles, shingles; clay,
  glaze, wax, leather in four dyes, paper, pewter, bottle glass, wicker, straw, linen, ticking, wool in two dyes,
  sacking, velvet, copper, cast iron, a dial's face, pitch and glowing embers (`ember`, emissive) are plain colours until they have
  sheets of their own; the engine draws no transparency, so glass is opaque and dark). A `.glb` refers to them by relative URI, never embeds them: the engine loads a sheet once
  and every prop shares it (`AssetManager`), in memory and on the GPU.
* **UVs** are in metres of the texture (`metres_per_repeat`), along the wood's grain (`grain`, default the
  longest side). The board textures have eight boards per repeat running along V: a board-sized part
  (`board=True`) is mapped onto exactly one of them, so the texture's dark gaps fall on the part's edges. Stone
  and plaster stay upright (`grain="y"`), and the pieces of a wall around an opening share the wall's own UVs
  (`aligned=True`), so the stones run on across them.
* **LODs** are authored, not decimated: each part says which levels it belongs to (`lods`). LOD0 is every board,
  LOD1 a side as one slab (no nails, braces or straps), LOD2 the silhouette (a crate is one box). The engine draws
  the lighter files as a prop grows small on screen, and none past its draw distance (`Renderer/LevelOfDetail.h`).
* **Collision**: a family adds boxes (`Prop.collide`: a table's top and legs, a chair's seat and back), or the
  prop gets one box around it. `Tools/BuildDemoProject.py` `add_prop` places a prop with its boxes as children.
* **Determinism**: every random choice (which texture board a board shows, where a texture starts) comes from a
  seed made of the family and the variant's names, so a regeneration that changes nothing changes no file.

## Checks

`generate.py` checks everything it writes (and `--check` what is there); the tests check the committed files too:

* each `.glb` reads as glTF 2.0; every triangle winds the way its normal points; UVs are numbers;
* the base lies on the pivot (y = 0 within 2 mm) and the footprint's middle within 15% of the pivot; a held prop
  (`PIVOT = "grip"`: its pivot is where the hand closes) has the pivot inside its bounds instead,
  a floor with relief (`PIVOT = "floor"`) may reach 6 cm below it, its joints; a wall's facing (`PIVOT = "face"`) as well,
  and its pivot lies on the wall's face;
* triangles within the family's size class (config.json `budgets`: clutter 500, furniture 2,000, big 5,000,
  hero 10,000, masonry 30,000), LOD1 and LOD2 lighter (about 50% and 15%, or under 120 and 64 triangles for light props);
* every texture a prop names exists inside the project's assets; collision boxes exist;
* the provenance's triangle counts match the files, and the committed files are what the scripts make.

## Families

| Family | Variants | Triangles (LOD0 / 1 / 2) |
|---|---|---|
| crate | banded, large, long, small | 252-504 / 108 / 12 |
| barrel | keg, water, wine | 304-464 / 172-296 / 38 |
| chest | dowry, strongbox, travel | 300-336 / 108-144 / 12 |
| table | feast, kitchen, small | 132-192 / 108 / 60 |
| chair | plain, slatted | 156-204 / 108 / 48 |
| stool | milking (legs splayed out), tavern (upright legs, stretchers) | 96-108 / 96-108 / 56-60 |
| bench | long, short | 96 / 72 / 36 |
| shelf | cellar, kitchen, low | 108-156 / 72-108 / 36-48 |
| wine_rack | barrel, wall | 288-1032 / 144-312 / 60 |
| door | cellar, house, leaf, inner, inner_back, inner_dark | 336-372 / 72 / 12 |
| pottery | bowl, jug, mug, storage_jar | 412-476 / 180-236 / 20-32 |
| bucket | washtub, well | 212-236 / 60-68 / 16 |
| candlestick | pricket, table | 126 / 74 / 20 |
| book | standing, lying, stack (four), open (the library's readables) | 48-192 / 12-48 / 12-24 |
| bookcase | tall (filled with books of mixed sizes and dyes), tall_empty, low | 120-1200 / 108-180 / 48-60 |
| tableware | plate, platter (pewter), goblet, trencher (wood) | 12-444 / 12-276 / 12-64 |
| bottle | wine, squat, tall (dark glass, corked) | 260 / 164 / 56 |
| burning | cluster: `candle`'s cluster burning, its wax lit from inside (`emissive_map`, `wax_glow.py`) and run down | 902 / 270 / 92 |
| candle | stub, cluster (three on a dish), chamberstick | 138-302 / 82-174 / 42-56 |
| cutlery | knife, spoon, ladle | 48-120 / 36-72 / 24-40 |
| basket (Blender) | round (a handle over it), laundry (side grips), bread | 444-1052 / 176-400 / 16 |
| tool | broom, spade, pitchfork, hoe (standing on their working end) | 46-138 / 46-114 / 22-54 |
| bed (Blender) | plain (plank frame, headboard), grand (dark wood, footboard, two pillows), pallet (straw on the floor) | 1072-1468 / 368-476 / 54-118 |
| cloth (Blender) | tablecloth_feast, tablecloth_kitchen (fitted to those tables, to the floor), blanket_folded, pillow, rug | 48-1584 / 16-476 / 10-48 |
| sack (Blender) | grain, flour (tied with a cord), open (rolled mouth, grain inside) | 360-388 / 140-176 / 32-44 |
| curtain (Blender) | window, tied (drawn back with a cord), doorway (sacking) | 1100-1756 / 380-604 / 52-76 |
| frame | portrait_gilt, landscape_dark (ebony, a brass lip), painting_oak: picture frames for ArtStudio's pictures, which hang in them as a canvas (`add_picture`) | 156 / 60 / 12 |
| wall | plaster_4m, plaster_window, stone_2m, stone_4m, stone_door, stone_window, rubble_2m, rubble_4m, rubble_door, rubble_window (the town's houses: the stone at half the size; this window's wall is a whole 4 m bay, the other kinds' 2 m) | 12-132 / 12-108 / 12-48 |
| beam | ceiling_4m, ceiling_6m, post, post_braced | 24-60 / 12-60 / 12-24 |
| stairs | cellar, short, storey | 48-300 / 24-156 / 12-48 |
| floor | boards, boards_dark (4 x 2 m), flags, cobble (4 x 4 m), tiles (2 x 2 m) | 12-120 / 12 / 12 |
| roof | slope (4 m of shingles on rafters, 40 degrees), ridge, gable (6 m, plaster in a timber frame); gable_steep, slope_steep, ridge_steep (55 degrees: a 4 m house front turning its gable to the street) | 36-108 / 36-44 / 8-12 |
| arch (Blender) | round, pointed (1.6 m openings in 4 m walls), passage (2.4 m, dark stone) | 904-1016 / 360-408 / 120-132 |
| vault (Blender) | barrel (3 m span), barrel_ribbed (4 m long, a dressed rib), crypt (2.4 m span) | 196-592 / 100-208 / 52 |
| column (Blender) | round (3.6 m), crypt (2.4 m, stout), pier (square, chamfered) | 220-344 / 60-184 / 36 |
| fence | picket, rail, railing (iron, spiked) (2 m), trellis (the vineyard's posts and wires, 3 m) | 60-360 / 60-204 / 24-60 |
| weapon (held) | blackjack, crossbow, sword, sword_sheathed | 96-140 / 48-92 / 12-36 |
| lantern (held) | hand (horn panes that glow: `emissive`, `KHR_materials_emissive_strength`), cold (the same, out) | 184 / 88 / 36 |
| staff (held) | witch (a knotted dark shaft, a brass lantern on top, its horn orb glowing; the grip 0.86 m above the foot) | 472 / 309 / 64 |
| bar | counter (3 m), short (1.4 m): dark boards on top, a planked front, a brass foot rail, a shelf behind | 292-448 / 84 / 24 |
| cask | great (lying on its cradle, 1.65 m tall, a brass tap in its front head), bar (on the counter) | 494-818 / 248-480 / 56 |
| tankard | wood (staved, two hoops), pewter (its lid standing open) | 212-300 / 132 / 32 |
| sconce | torch (an iron sconce on the wall, a pitch-wrapped torch in it; the flame is the scene's), empty, candles (two on brass arms) | 140-288 / 40-124 / 12-24 |
| still | copper: a firebox with glowing embers, a copper pot, column and helmet, the swan neck to a condenser, brass gauges, a valve wheel, a whistle, a keg | 1378 / 756 / 192 |
| stove | box: cast iron on bowed legs, embers behind its grate, a brass hob rail, the flue to the ceiling | 604 / 188 / 36 |
| timber | upper_4m, upper_window (a half-timbered upper storey, 4 x 3 m: plaster between posts, rails and braces; leaded glass), jetty_4m (the bressumer and joist ends the storey stands out on, 0.4 m over the ground floor); upper_boards_4m, upper_boards_window (boarded between the timbers) | 108-216 / 24-108 / 24-60 |
| weeds | tuft, tuft_dry (grass at the foot of walls, blades leaning out), straw (spilt from a cart); a thin plate collides | 144-264 / 72-156 / 36-60 |
| ivy | patch, tall, corner (stems climbing a wall, dark leaves over a mass of darker blobs, thinning upwards; the pivot 3 cm in front of the wall) | 1236-3132 / 828-1980 / 36 |
| planter | pot (clay, a shrub), tub (a half cask with a bush), window_box (herbs in a dark box under a sill) | 1102-1604 / 600-880 / 60-87 |
| cart | leftovers (a two-wheeled handcart heaped with a feast's scraps; shafts at the back, at the hands' height) | 2126 / 854 / 144 |
| shutter | ground_open, ground_closed, upper_open, upper_closed, upper_hanging (ledged board leaves by a window; one leaf off its lower hinge), manor_open, manor_closed (the manor's taller windows) | 240 / 72 / 24 |
| bracket | lantern (an iron wall arm, a horn-paned lantern hanging from it), lantern_amber (the lane's: warmer panes), sign (a longer arm, a dark oak board on chains with an iron rim; the picture is the scene's) | 156-196 / 72-100 / 36 |
| bones | skull, skull_side, long, skull_old and long_old (stained, for close by), heap, niche (two ledges of skulls over stacked bones), shelf (an ossuary's stone shelf, three rows of skulls) | 176-9924 / 104-4740 / 28-780 |
| tomb | sarcophagus (carved panels, a lid pushed aside), corbel (a stone bracket for candles), reliquary (a silver house-shaped casket) | 48-576 / 48-144 / 36-48 |
| tunnel | frame, frame_broken (pit props), rubble_long, rubble_short, rubble_scatter, roots (through a roof) | 432-1080 / 120-396 / 42-100 |
| catacomb | entry, crypt, east, north, ossuary, link, far, tunnel: the slice's catacombs as one continuous masonry (vaults, arches, niches) over the level's plan (`PLAN`, the same metres as `CATACOMB_PASSAGES`); LOD1, not drawn, is also the vaults' collision | 364-3604 / 236-1192 / 14-158 |
| masonry (Blender) | crypt, north, column, sarcophagus: the crypt's stonework with real relief ("Relief" below), over `catacomb`'s plan and `tomb`'s shapes | 2112-23306 / 144-8580 / 48-4066 |
| grating | vault: a barred opening with the night behind it, the visible source of moonlight underground | 144 / 108 / 60 |
| manor | room_* (each room's walls, floor, ceiling, trim), front_* (the four faces with their windows and doorways), roof, stairs_back, stairs_grand: the slice's manor over the level's plan (`GROUND`, `UPPER`, their openings; the same tables the level's collision boxes are made from) | 160-4674 / 52-2226 / 30-306 |
| manor_oak | dining_, drawing_, kitchen_, hall_ceiling (single boards, hewn beams, the kitchen's joists), dining_panels, drawing_panels (raised oak panelling round the doors and windows), dining_floor: the manor's ground-floor joinery over `manor`'s plan, whose shells leave these surfaces out (`BOARDED`) | 2092-5124 / 428-3172 / 50-244 |
| duel | room_*, ceiling_*, panels_* (each of the nine rooms of the two-player test map over the level's plan, which is this file's `COLUMNS`, `ROWS`, `HEIGHTS`, `DOORS`, `OPENINGS`: `manor`'s shell, `manor_oak`'s panelling, `taproom`'s boards), torch_stand, lamp_stand, pedestal, case (a display case) | see each `.json` |
| duel_stone (Blender) | <room>_<side>: the stone walls of its hall, kitchen, courtyard, cellar and chapel, in relief | 6261-8742 / 2503-3496 / 751-1049 |
| duel_house | room_*, ceiling_*, panels_*, front_* (the thirteen rooms of the two-player game's second map and its four fronts, over the level's plan, which is this file's `ROOMS`, `DOORS`, `ARCHES`, `CASEMENTS`, `DUCTS`), steam_clock, tall_hedge, yew | see each `.json` |
| duel_house_stone (Blender) | <room>_<side>: the stone walls of its kitchen, boiler room, courtyard, vault and hall, in relief | 5951-8432 / 2379-3371 / 713-1010 |
| manor_stone (Blender) | hall_*, kitchen_* (each room's four walls with real relief, the plan's doors and windows cut out; `manor`'s `RELIEF`) | 5390-7487 / 2156-2994 / 645-898 |
| manor_grounds (Blender) | front_* (the ground storey of the four fronts in relief stone, the plinth's course and the corner stones, over `manor`'s plan), wall_a, wall_b, wall_c (5.2 m of garden wall, a pier at the joint), gate_pier, low_wall, well_side, well_end | 576-12258 / 160-4499 / 52-1090 |
| furnishing | feast_table, sideboard, work_table, hearth, fireplace, chamber_fireplace (burnt down to embers), chandelier, coat_stand, settee, cabinet, desk, wardrobe, nightstand, bath | 144-1008 / 72-460 / 12-24 |
| library | case_a, case_b, case_c (bookcases full of books), ladder, wing_chair, globe, reading_desk, desk_lamp, screen (a draught screen, chest high) | 120-1770 / 84-464 / 12-60 |
| chamber | four_poster (the mayor's bed), dressing_table, washstand, clothes_horse (washing hung to dry, chest high) | 1092-4896 / 232-1312 / 24-128 |
| taproom | floor, ceiling, beams (with corbels, knee braces, joists, the mantel and the lintels): the tavern hall's timber; dresser (full of crockery), larder and herbs (poles of hams, onions and herbs under the joists), pot (over the hearth's fire) | 428-3088 / 180-1116 / 24-192 |
| taproom_stone (Blender) | north, south, west, east, hearth: the tavern hall's walls with real relief, their windows, the hearth | 4638-9619 / 1755-3755 / 635-1176 |
| street_stone (Blender) | west_*, east_*, tavern (a house's ground floor, two bays: relief stone, quoins, windows, door frame, the jetty's braces), north_house, churchyard, gate, kerb, chimney, tower | 220-10143 / 12-3708 / 12-1548 |
| street_cloth (Blender) | bunting_north, bunting_south, washing: what hangs across the lane, one model each | 536-928 / 188-272 / 18-60 |
| garden | hedge, fountain, vines, gate_leaf | 762-3712 / 84-792 / 12-34 |
| food | roast, ham, loaf, cheese, apples | 43-336 / 43-144 / 12 |
| loot | plate, goblet, snuffbox, candelabrum, jewel_box, ring, ledger, ledger_open, inkwell, purse, key, bell, hand_bell: what the thief takes or rings | 36-471 / 24-248 / 12-83 |

**Held props** (weapon, lantern) have their pivot at the grip, the grip along +Y (a crossbow's stock runs forward
along -Z, a lantern hangs down along -Y). The game hangs them on a bone through a socket: `SOCKETS` in
`Tools/BuildDemoProject.py` (bone, offset, rotation; written to `Scripts/AI/Sockets.lua`), moved between sockets by
`Scripts/AI/Props.lua`. They are shown on the characters in the character lab (`docs/CharacterLab.md`, Hands), not
in the prop lab.

A new family: copy the closest script, set `FAMILY`, `BUDGET` and `VARIANTS`, build it from boxes and lathes, add
it to `families/__init__.py`, run `generate.py`, add it to the prop lab (`PROP_LAB_ROWS` in
`Tools/BuildDemoProject.py`), render the lab and look at it. Real sizes: a chair's seat at 45 cm, a table at 76 cm,
a door the thief walks through at 1.4 m.

**The levels' doors** are these plank doors: `add_door` in `Tools/BuildDemoProject.py` gives every hinged door
(`Scripts/World/Door.lua`) the model made for its leaf (`door_variant`: `house` for 1.4 m leaves, `inner` for 1.2 m
ones, `inner_dark` when locked, `inner_back` for the second leaf of a pair, whose front is on +Z so that both leaves
show their straps on the same side), fitted to the leaf by a scale within a few percent. The kinematic panel stays the
8 cm slab it always was (what guards, the thief and the lamps' shadow rays meet), coloured as the boards are drawn
(`DOOR_ALBEDO`, their sheets' mean linear albedo) for perception; the model hangs in it as its `Leaf`, drawn only. A
test walks every door of every level (`LevelTests`, "Every level's doors").

## Dressing house fronts

`propgen/facade.py` places the fronts' dressing by rules instead of by hand: shutters (open, closed, one hanging),
window boxes, pots and tubs by the doors, ivy, rain pipes where houses meet, weeds at the walls' feet and along a
kerb. A scene describes its fronts (`Facade`: the openings, what is fixed on the walls or stands at their foot, the
houses' joints, the kerb), picks `Rules` (shares, clearances, a seed) and gets `Placement`s: what, and where along
which front and storey. It stands them on its own walls (`street_dressing` in `Tools/BuildDemoProject.py`).

The rules: nothing in or before a doorway; nothing over a window but its own shutters and box; open shutters only
where the wall beside the window is clear, else closed, else none; a lit window never shut; ivy clear of lanterns
(0.6 m) and frames (0.25 m), on one house; pipes at joints, clear of openings; weeds never before a door or on a
planter. The same plan and seed give the same street; another seed another street.

## Blender

Most families need no Blender: boards, beams, staves and iron are boxes and lathes, which the kit builds exactly,
with UVs on the texture's boards, in a few milliseconds and the same bytes every time, and which CI checks on
Windows without installing anything. Blender 4.5 LTS (the one `Tools/ImportCharacters.py` uses, in the application's
usual place or `$BLENDER`) builds what the kit does not: stone blocks with bevelled edges, which catch the light
along every joint, and the soft shapes of beds and cloth, modelled in their resting shape (no cloth simulation).

* **A Blender family** says `ENGINE = "blender"` and builds with the kit in `propgen/blender_kit.py`: `block`, `prism`
  (a convex polygon extruded: a voussoir, a keystone), `lathe` (also facing inwards), `disc`, `tube` (a round rod
  swept along a path: a basket's handle and rim), `surface` (a curved sheet, shaded round with Blender's vertex
  normals), `polygon` (a flat cap), `cushion` (a stuffed shape bulging from a seam: pillows, mattresses), `drape`
  (cloth laid over a top and falling over its edges in folds: blankets, tablecloths) and `sheet` (cloth with a back), each with a `bevel` for LOD0 (the other levels get the plain block), and `collide`.
  UVs are metres of the texture in the prop's own coordinates: "box" projects each face along its main axis, so the
  stones of a wall and its voussoirs run on; "arc" unrolls a vault around its curve; "lathe" a column's shaft.
* **How it runs**: `generate.py` starts Blender once per family (`--background --factory-startup`, about 1.5 s),
  which builds every variant with bmesh and hands the faces back as JSON; PropGen's own writer, provenance and checks
  do the rest, so a Blender prop is made, named and checked like every other. The provenance records Blender's
  version; the output is the same bytes on every run.
* **Relief** (`propgen/relief.py`, the families `masonry`, `taproom_stone`, `street_stone`, `manor_stone` and `manor_grounds`; walls with openings and leaded windows: `propgen/stonework.py`): a surface sampled every 2-3 cm is pushed into the wall by its
  texture's own height map (the metallic-roughness sheet's red channel), then thinned by Blender's Decimate, which keeps
  the triangles at the stones' edges. Only for a place the player stands in: about 10 times the plain piece's triangles.
  `SHARED = True` stores equal corners once, a third of the vertices.
* **Without Blender** (CI, Windows): Blender families are skipped by `generate.py`, and the tests check that their
  provenance names today's scripts (`source_hash`): changing a Blender family's script without regenerating it on
  a machine with Blender fails the build. With Blender (the owner's Mac) the tests rebuild them and compare.
* **Blender MCP** (the official server needs Blender 5.1 or newer) waits until a family needs tuning by eye with the
  owner watching (`docs/Roadmap.md`, props part 2): it drives the same `bpy`, and what is worked out there goes back
  into the family's script.

## Tests

`Tools.PropGen` (CTest, any Python 3): the facade kit's rules (`test_facade.py`: the same seed the same dressing, nothing
overlapping on a wall or over another's opening, ivy clear of lanterns and joints, lit windows never shut, one shutter
hanging at most, nothing before a door), the kit (faces out, UVs along the grain, a board on one texture board,
lathes and caps, prisms, the Blender kit's UVs, the seed), the Blender families where Blender is (bevelled LOD0 the
size of LOD1, faces wound with their normals, an arch's opening free up to its springing, a vault's intrados facing
its axis, a basket's inside facing its axis, a tablecloth clear of its table, a bed's blanket and pillows above its
mattress), the writer and reader (round trip, float32 bounds, URIs not embedded, the same bytes
twice, broken files rejected), the checks (a good prop passes; off the pivot, inside out, over budget, heavy LODs and
a missing texture fail), and the committed props (all pass, all match their scripts). In the engine,
`PropLab: every generated prop loads...` (LevelTests): triangles and bounds as the provenance says, one oak sheet
shared by every prop, collision boxes in place, the court's round arch passable under its springing and solid above,
a plate lying on the feast table in the clutter corner, the grand bed solid up to its mattress's top.

**The architecture court** in the prop lab (east of the rows, `add_architecture_court`) puts the kit together: the
arches in a row, the ribbed vault on two walls, a roof from two gables, two slopes and the ridge, columns, fences and
the floors (`docs/art/props/proplab_court.png`, `_arches`, `_vault`, `_columns_roof`, `_fences_floors`). **The
clutter corner** west of the rows (`add_clutter_corner`) lays the feast table with pewter, bottles, cutlery and
candles, puts books on a small table and bookcases behind, baskets and tools in front (`proplab_clutter_table.png`,
`_books`, `_clutter_corner`). **The bedchamber** south of it (`add_bedchamber`) puts the beds against a plaster wall
with curtains at its window, a chest with a folded blanket and a pillow, a rug, the tables under their cloths and
sacks (`proplab_bedchamber.png`, `_beds`, `_cloth`), and the game's pictures in their frames on its wall (`_pictures`, `_picture_frame`).

**Pictures on walls**: a frame is a prop without its picture; `add_picture(doc, picture, position, yaw)` in
`Tools/BuildDemoProject.py` hangs a frame (`PICTURE_FRAMES`: which frame a picture takes) with its back on a wall's
face and puts a thin canvas (the built-in cube, the picture as its albedo) in the opening. The opening is the
picture's shape (the frame's `canvas`), so one frame serves every picture of that shape.
