# Scene standards

What every scene the owner will look at meets before it is handed over. Written from the tavern (2026-12-17), where
the owner's first look found each of these. The world's look is [`World.md`](World.md); building the content is
`Tools/BuildDemoProject.py`; playing it is a drive (AGENTS.md, rule 7).

## Nothing passes through anything

* **Props fit what holds them.** A shelf's item is lower than the gap above its board (less 2 cm) and no deeper than
  the board; a laid item sits on the top it stands on, its footprint inside the top less its rail or lip. Read the
  sizes from `prop_provenance(family, variant)["bounds"]` instead of guessing; what does not fit goes on the floor
  beside it.
* **Seated characters are checked from the side.** Render every seated or leaning character in profile (a camera
  1.6 m to its side, at hip height) and look for the seat, the table's top or its apron inside the body.
  - A seat's height matches its table: benches and chairs (0.45 m) at tables (0.74-0.76 m), tall stools (0.62 m)
    only at the bar (1.05 m). A stool at a low table puts the thighs into its top.
  - No cloaks on seated characters: a cloak is skinned to the thighs and falls through the seat.
  - The feet go `SIT_BACK` forward of the seat's centre, the hips at the seat's height; knees clear the table's
    apron.
* **Faces are checked close up** (a camera 0.5 m before the face): the model's hood cuts through a woman's cheek
  (hats instead), and buzzed hair under a cap ends in a hard line at the nape (longer hair under it).
* **Standing characters keep 0.15 m from furniture and walls**, as their capsules do; a character's hands may reach
  a counter, never into it.
* **Nothing floats.** A set-down prop's centre is over the top it stands on, its footprint inside it; the test
  "Nothing set down in the demo's scenes floats" casts a ray under each one in every scene.
* **Props against walls touch them**: placed from their bounds (`x = wall - depth`), never by eye, so nothing floats
  off the wall or sinks into it.
* **House fronts are dressed by the facade kit** (`Tools/PropGen/README.md`, "Dressing house fronts"), not by hand:
  describe the fronts (openings, lanterns, what already stands at their feet) and choose the rules and a seed; look
  at the result in renders and change the plan or the seed, never move a piece by hand.
* **Every scene the owner plays has a frame budget** in its drive (`docs/Automation.md`, "A scene's frame budget").
* **Small props cast no shadow map shadow**: `add_prop` leaves props lower than `SMALL_PROP_HEIGHT` (15 cm: mugs,
  bowls, plates) out of the lamps' shadow maps; contact shadows ground them. Pass `shadows=True` for one that must.
* **Copies of a prop vary** (`MeshComponent::Variation`, `PROP_VARIATION` in `Tools/BuildDemoProject.py`): a new
  family gets its amount there (movables and growing things most, furniture less); walls, doors, stairs and what glows
  or moves stay at 0.
* **Lights sit outside solid bodies** (the "No lamp in a solid body" test): a flame's light is a child just above or
  in front of its wick, and blockers are moved around it.

## Surfaces

* **One material per wall, floor to ceiling.** No hard horizontal joins between unlike materials (panelling against
  plaster); where two materials must meet, a real piece covers the join (a beam, a skirting board, a sill).
* **Every texture at its real size.** A tiled material's repeat is set from the surface's metres and the texture's
  real size (the tavern's rubble: a 1.6 m repeat, stones about 0.35 m high), never by stretching one repeat over a box. Neighbouring
  pieces of one wall use the same density, so courses line up.
* **Grime where hands, feet and smoke go**: every interior's `Room` sets `Grime` (about 0.6) and `GrimeReach` (about
  0.7 m), which darkens the foot of its walls, its corners and the line under its ceiling. Soot over every torch and
  fireplace, and stains where people drink and walk, are decals (`DecalComponent`; the tavern's `TAVERN_SOOT`,
  `tavern_decals`): render them on and off and check they read from the hall's usual views. For a fair on/off pair, pause
  the scene, set the lamps' `Flicker` to 0 and take each shot after a few warm-up shots of the same camera (walking
  lights, flicker and the fog's history change a frame more than a decal does). Outdoors at night they read less than
  indoors: keep those that show (mud and spills, soot by lamps) and drop long faint bands that meet many draws.
* **A place the player stands in is modelled, not boxed**: walls with real relief (`propgen/relief.py`), a floor of single
  boards, beams with braces (PropGen's `taproom`, `taproom_stone`); the plain boxes stay as collision only
  (`drawn_elsewhere`), their faces on the stones' faces. A model's wall has no thickness: let it run 10 cm on behind its
  neighbours, line every opening as deep as the wall and put something dark behind it, or the sky shows through the gaps.
* **A big dark room shows its shape by its woodwork**: raised panels (PropGen's `manor_oak`) and beams catch a candle on every
  edge where a picture of panelling stays flat. A patterned floor seen at a low angle must still read as what it is: thin
  light vines on a dark carpet look like cracked paving.
* **Relief on boxes and tiled surfaces**: AssetGen materials take `parallax` in `tiled_material` (0.03 for a 1.6 m stone tile,
  0.01 for planks); check a wall at a slant near a lamp: above about 0.05 the stones smear.
* **Start from an environment preset** (`Penumbra/presets/EnvironmentPresets.json`; the editor's Environment
  right-click menu, `environment.apply_preset`, or `add_environment(doc, preset=...)` in `BuildDemoProject.py`):
  `NightStreetAfterRain` (the street's), `CandleLitInterior` (the tavern's), `Cellar`, `Church`. Each sets fog,
  wetness, grading and ambient occlusion together and says what goes with it (the moon, the rooms' `Grime`, `Bounce`
  and `SkyLight`). Change a place's look from there; a look two places share becomes a preset.
* **Colour grading**: the presets' is the start (cool shadows, warm lights, contrast 1.08, vignette 0.3, grain 0.12);
  compare a stronger and a weaker one in renders; never so strong that the darks lose detail.
* **Bounce light in lamp-lit interiors**: the `Room` sets `Bounce` from what its sides are made of (0.3 for dark
  stone, wood and soot, 0.22 in the tavern; up to 0.4 for whitewash; 0.14 for the library, dark oak and books on every wall; 0.2 for the mayor's bedroom). Compare 0.15, 0.3 and 0.45 while the scene runs
  (edit mode spreads the light evenly, which looks flatter): too much leaves no dark corner for the thief.
* **Projections are lit like their wall.** A surface that stands out of a wall (a chimney breast, a pillar) stays
  shallow next to wall lamps, or gets its own light; a deep box beside a torch hides its face from it and reads as a
  flat dark slab.

## Light

* **Every light has a visible source** (a flame, a lamp, a window), and every visible flame a light.
* **Night interiors**: the sky light under 0.1, warm sources (torches, candles, the hearth) and darkness between them;
  a thief has shadows to use. Candles on each table; few wall lights, a pool of light each: seven equal torches lit the
  whole tavern alike and flat, three with the hearth and the candles give it depth. A small flame's `SourceRadius` is
  0.35-0.5: what stands beside it is far brighter than the wall.
* **One cold light against the warm ones**: the moon at a window (a spot light just inside the panes, falling on the
  floor; a weak point light at a second window). Inside the `Room`, or the room keeps it out.
* **No bright floor behind a door a guard watches**: moonlight inside the garden door drew the thief's outline for the watch
  outside (a stimulus of 1.22 instead of 1.02). Put the pool of light to the side.
* **Night outdoors is cold, its lamps are orange.** Fog that takes much lamplight (`FogScattering` above about 0.15) turns the
  whole lane the lamps' brown; keep it low, give the fog and the shadows the cold colour, and put the moon behind what the
  thief looks towards: wet cobbles then glitter at him.
* **A big building needs the moon on the side the thief comes from.** Unlit, a front is a black cut-out however good its stone.
  A weak moon that rakes it (0.2 over the manor's grounds) shows the relief and gives every hedge a shadow to use; check the
  light gem on a grid, since it lifts the whole open ground at once. Its shadow maps are dear (1.4 ms on Medium at the manor):
  what throws its shadow outside the level casts none.
* **Shadows from a few lights only**: the strongest per wall and the hearth; the rest without shadows, so the frame
  stays in budget.
* **Ambient occlusion is part of the lighting.** Lamp-lit interiors set `SSAORadius` to the room's scale (about
  1.2 m), `SSAOIntensity` about 2 and `SSAODirect` 0.8+, so corners, the foot of walls and the space under furniture
  darken as bounce light would leave them (`CandleLitInterior`). Contact shadows are on by default
  (`ContactShadowLength` 0.25 m): look for legs and props that seem to float without them, never turn them off to
  save time without measuring (`Rendering.md`).
* **Every surface a fire faces is lit and textured**: a firebox's inside is sooted stone with its own weak glow, never
  a flat black box darker than the wall beside it.
* **Bright metal is small.** Brass and pewter catch every flame: keep thin metal parts rough enough (0.4+); the renderer's
  specular anti-aliasing widens a highlight that would flicker, it does not make a polished rail matte.

## Handing it over

* Screenshots come from the engine without the HUD and the fog of war (`entity.remove_component` on the player's
  `Script` and `FogOfWar`), from where the player will stand, plus close-ups of seated characters and of every shelf.
* A drive walks what the owner will walk and checks what the scene promises (lights lit, characters animating,
  blockers blocking), run in a window on the Mac and in CTest.
* Sounds in a scene are only the owner's accepted ones; a missing sound is left out, never a broken path.
