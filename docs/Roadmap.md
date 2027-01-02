# Roadmap

Ideas approved for Penumbra, in the order we plan to build them. Each package lands as one PR. Sizes are
working sessions: S = under one, M = one or two, L = three or more. Mechanics are numbered as in
[`research/Thief.md`](research/Thief.md).

## Done

**A. Guards that think** (navigation + hearing + reactions): Recast/Detour navmesh and agents, 0-10
loudness scale, sound around corners along the navmesh, surface-dependent footsteps and landing noise,
noisy physical objects, reactions that last in proportion to the stimulus, search behaviour, alert memory,
the `AILab` scene and the noise probe. Covers #3, #4, #5, #15, #16 and #18. The noisemaker arrow (#10) was
left out on purpose.

**Area and world events**: the scene's random seed (`--seed`), event zones (the cook in the kitchen
drops a knife, bangs a pot), the storm (rain, lightning that lights the player and dazzles guards,
thunder that masks footsteps), dogs, and the competition between a distraction and a guard's reaction
(`ai.explain_away`, `Diligence`). Out of scope, decided together: rain visuals (needs a particle system,
M-L), realistic voices and howls (need CC0 sound packs), NPC daily schedules (L).

**C1. Takedowns, bodies and talking guards**: the use key (#22), blackjack (#13), sleeping gas (#11),
bodies found by other guards and carried away (#14), shouts that spread the news, barks with subtitles
and a servant who runs to the alarm bell (#17). Out of scope: real voices (need recordings), ragdolls (a
body is a death animation, carried rigidly on the shoulders; ragdolls would be a package of their own, L).

**Arrows that matter**: health and the `Damage` / `Alarm` stim actions (fire arrows hurt and kill; a
guard hit by any arrow searches where it came from), arrow impact noise by surface, arrows seen in flight
through the contrast model (a dark arrow against a bright background, a burning one in the dark), a
capped motion factor, and carried bodies resting across the shoulders.

**Touch beats shadow** (S, after playtesting arrows: a guard following an arrow's flight walked into the
player in the dark and did not notice): contact between a guard and the player alarms the guard whatever
the light, both when he bumps into the player and when the player bumps into him; a figure right in front
of a guard is made out in the dark, slowly enough to back off.

**C2. Mission loop**: game values kept across scene loads (`game.get/set`, `--set`), a title screen
with the briefing and the choice of difficulty, missions described as data (`Scripts/Missions/*.lua`,
docs/Missions.md) with loot, item and no-kill objectives per difficulty (#21), loot to take and purses
and a key to pickpocket from behind a calm guard (#23), the gate that only opens once the objectives are
done, and the end-of-mission summary (time, loot, pickpockets, knockouts, kills, alarms, bodies found).
Out of scope: a real UI toolkit (menus are text drawn by scripts), saving mid-mission, loot that moves
with the hips (purses ride on the NPC's root, not on a bone).

**macOS as a development platform** (L): the game ships on Windows (Direct3D 12); a Mac (Apple Silicon) is
an equal place to develop it. A portable build (clang, POSIX ports of the few Windows-only pieces,
cross-platform build/test scripts) and a Vulkan renderer through NVRHI that runs on macOS via MoltenVK
(`--vulkan` selects it on Windows too, so both backends are tested on one machine). Shaders stay HLSL,
compiled by DXC to DXIL and SPIR-V. Polish after the first days on an M1 Pro: the Vulkan driver is chosen
deterministically (MoltenVK over KosmicKrisp, `PENUMBRA_VULKAN_DRIVER` to force another, the choice in the
log) and third-party code compiles without warnings on every compiler.

**B. Thief's workshop** (two PRs): light switches (#24): a wall switch puts its lamps out (lights,
glowing lanterns and what guards perceive), and a calm guard or servant who sees a dark lamp walks
over and lights it again. Moss arrows (#8, key 4): a patch of moss on a floor (footsteps -3), nothing
on a wall. Doors (#20): hinged, kinematic doors that block sight and light while closed and muffle
sound (`Surface.SoundLoss`, straight through and along the navmesh, which runs through doorways);
NPCs open them and shut them behind them. Locks and keys (#19), as the owner designed it: the right
key (a Mission item, the captain's cellar key) opens at once; otherwise a progress bar stands at the
lock over random W/A/S/D letters to press in order (at first in the world, hidden by whatever stood in
front; since 2026-12-27 on the screen, over everything: the owner found the letters behind the thief's
own body while playing); a wrong key slips one pin back; the thief stands still while picking, F gives
up. The Stealth level's new cellar has a locked door on GuardA's round. Out of scope: lockable chests
(the lock works on any door-like script, chests need their own lid), guards noticing doors left open.

**Test levels**: `Cloister` (a square garden ringed by covered corridors, a pair of doors into it from
each side, east and west wings; two guards walk the ring opposite ways; from the east wing to the west
as a mission) and `PhysicsLab` (a ramp up to a table with a copper jug: push the table down, or shoot
the jug off and let the guard hear it). Doors now open only for NPCs heading at them, not for those
walking past along a corridor.

**Playtest fixes** (from playing the cloister): the HUD is laid out for 1080 lines and scales up on taller
screens (`ui.scale()`: a Retina Mac draws it twice as large), an F1 controls panel (up for 15 s when a level
starts); the camera sweeps a sphere (`physics.spherecast`) to the shoulder and back along the boom, so it
no longer sees through walls; the crossbow (the main weapon from now on) aims with the right mouse button
(a dot at the centre) and shoots with the left, which stays free for another action when not aiming;
crossbow bolts with a shaft, a head and glowing fletchings; a compass strip (top right, `north_yaw` per
level, no position: no minimap, ever); guards see a 130 degree cone: a 90 degree focus plus 20 degree
bands each side where the thief's contrast counts half (`FocusFieldOfView`, `PeripheralContrast`). NPCs
give way: an agent sees another NPC up to ~2 m ahead and steps to its right when they meet head on (both
do), goes round one who stands, and stops beside a waypoint another NPC already stands on (the two
cloister guards used to circle a shared corner for good).

**Ragdolls**: knocked out or killed, a guard or servant goes limp. Twelve capsules and a ball (hips,
spine, chest, head, arms, legs) built from the humanoid skeleton and sized to the rig, swing-twist joints
for the trunk, shoulders and hips, hinges for knees (backwards) and elbows (forwards); the fall starts
from the pose and speed he had, the body settles and sleeps, and his origin follows the hips along the
floor. Guards see a body by its parts (less of it behind a crate); a bolt shoves the part it strikes;
carried in the animation's pose, limp again when put down; `set_position` moves a limp body whole. The
PhysicsLab has a lookout on the ramp to knock out and shove down with bolts (an 18 degree slope is too
gentle for a body to roll by itself). Component `Ragdoll` (`Mass`, `RadiusScale`, `Friction`), Lua
`physics.ragdoll_start/stop/active/impulse`. Out of scope: ragdolls for the dogs (another skeleton),
per-bone tuning in the editor.

**Testing tools** (asked for before the fog of war, to test it): in the runtime, F3 shows performance (FPS and
frame times with a graph, CPU of the process and per simulation system, GPU time per frame, video and main
memory, draw statistics), F4 a debug panel (every guard's view fan cut by walls with focus and side bands, a
label with his state and how he sees the thief, rings around noises, test noises clicked into the level with a
loudness table of the game's sounds and a report of who hears them, guards ignoring the thief, pause, single
steps, time scale), F5 freelook (the camera leaves the thief and flies through the level), F6 pause. Dear ImGui
moved from the editor into the engine; shipping builds have the tools with `--dev`. See docs/DebugTools.md.

**Fog of war** (L): the thief sees only what his own eyes see, in the spirit of Darkwood. A view cone where the
camera looks (120 degrees, soft edge), a circle of awareness around him, out to 40 m and never through walls (an
eye depth cube rendered like a point light's shadow, tested per pixel); the rest is darkened and drained of
colour, and guards and bodies there are not drawn, though still heard. `FogOfWar` component on the player (in
every demo level), Lua `fog.*`, F7 and the F4 panel switch and tune it. See docs/FogOfWar.md. Leaning on Q/E
follows as its own package (it moves the eye; the use key must leave E first).

**In-game inspector** (asked for after playing the fog of war): with the F4 panel up, a click on a guard, a lamp,
a door or anything else selects the whole object (a guard, not his helmet; outlined in yellow) and an Inspector
window edits its components live, the ones that matter for its kind first (a guard's sight and hearing, a lamp's
light, a door's script), the rest folded, its parts below. A right click opens its menu: knock out, kill, calm
down, this guard ignores the thief, only his view cone, light off/on, move here, copy values (JSON for the level),
delete. The field widgets moved from the editor into the engine (`ImGui/ComponentInspector`) and serve both. Left
click selects by default; test noises take the panel's other mode or Shift+click. Edits are not saved.

**Mood lab** (S, approved: material for choosing the lighting, direction B: stylised realism, dark places, thick
fog, warm fire, cold astral lamps): the `MoodLab` scene (the cloister's stone, no guards, the thief, torches, fire
baskets and astral lamps in a warm east and a cold west zone), its variants in one Lua table
(`Scripts/MoodLab/Variants.lua`: base, fire, astral, mixed) and `docs/art/mood/MoodLab.jsonl`, which renders each
in a wide and a close shot (8 PNGs, byte-identical on rerun; CTest `Automation.MoodLab`). No engine change. The
results and the engine's gaps (no light in the fog, no local fog) are in docs/art/mood/README.md. The owner chose
variant C (mixed: warm fire and cold astral zones apart in thick fog) as the lighting direction.

**Volumetric fog** (L, approved after the mood lab: the look that makes thick fog read as fog): a froxel grid over
the view (160 x 90 x 64 out to 64 m, compute) lit by every lamp with a phase function and shadows where the lamp
has a shadow map (one tap, jittered, blended with the last frame), then integrated along every view ray and read
by the mesh and sky shaders. Height fog (`FogHeight`, `FogHeightFalloff`) and local fog boxes (`FogVolume`) shape
it; `VolumetricFog`, `FogScattering`, `FogAnisotropy` light it. The density lives in `Scene/FogUtils.h` and guards
see through the same fog (`PerceptionSystem::OpticalDepth`). About 0.45 ms of GPU on an M1 Pro. F4 tunes it live;
the mood lab renders v2 with it. See docs/Fog.md. Out of scope: guards seeing the glow (a thief against lit fog),
lit smoke volumes, more shadow slots for lamps.

**AssetGen: local 2D textures** (M, the owner's brief, Mac only): `Tools/AssetGen` generates tileable PBR
materials with FLUX.2 klein 4B (Apache-2.0) through mflux on Apple Silicon. The model is pinned to a revision,
the dependencies to `uv.lock`, in `Tools/AssetGen/.venv`, the weights in `HF_HOME` and never in the repository;
the 9B model (non-commercial) is refused. It tiles at generation (four rolled copies of the latent blended on
every step, a wrapped VAE decode), with a masking fallback. A seam test checks the edges, the middle and faint
lines. Normal map and roughness come from the albedo's brightness, and a provenance `.json` sits beside every
material. `setup.sh` checks, installs and removes it all (`uninstall --dry-run`); the
`penumbra-generate-texture` skill tells agents the rules. Demo: three stone walls (`docs/art/textures/v1`). No
engine change and no textures in the game yet: UV scale in the engine and the mood lab with textures are
proposals in the PR. See Tools/AssetGen/README.md.

**Texture tiling** (S, approved after AssetGen): `Material.UVScale` repeats a material's textures across the mesh UVs
and `Material.UVOffset` shifts them (albedo, normal, metallic/roughness and emissive alike; draw constants grow to 112
bytes). A 4 x 2 m wall of the built-in cube takes `UVScale` 4, 2 for a texture a metre across. Editable in the
editor and F4 (two-number fields), from Lua and the command API. Out of scope: world-space or triplanar mapping, so
the narrow sides of a stretched cube get the same repeats as its face.

**Mood lab with textures** (S, approved after texture tiling): the mood lab's walls wear two of the generated
stone walls (AssetGen variants 1000, light, on the garden walls and 1002, dark, on the outer walls and wings), in
`DemoProject/Assets/Textures/StoneWall` with their provenance `.json`; one tile covers 2 m of wall, the albedo
tinted x2 towards the flat greys it replaces. Renders v3 in docs/art/mood/README.md. The playable cloister keeps
its flat greys. Engine fix: the built-in cube's -Z and +X sides mapped textures turned by 90 degrees; all four
sides now stand upright (u to the right, v down).

**Mood lab cobblestone** (S, approved after the textured mood lab): a second AssetGen template, `cobblestone`
(floors seen from above, three variations); variant 1001 (dark granite setts; 1000 came out as brick-like rows and
1002 repeats its big stones visibly) paves the mood lab's corridors and wings, one tile per 1.5 m, in
`DemoProject/Assets/Textures/Cobblestone` with its provenance. Renders v3 redone. No engine change.

**Texture catalog** (S, approved after the cobblestone): `docs/art/textures/catalog/` keeps every generated
variant worth keeping, chosen or not, as its provenance `.json` with a note and a 512 px 2x2 preview (about
0.25 MB each); the full maps stay out of git and come back with `generate.py --from <json>` (byte-identical on the
same Mac; refuses another model revision or mflux version). `Tools/AssetGen/catalog.py` adds variants and writes
the index, which says which ones the game uses. Six so far: three stone walls, three cobblestones.

**Leaning on Q/E** (S-M, approved after the texture catalog): holding Q or E leans the thief left or right round a
corner, standing or crouching still (a movement key ends it): the eye he sees with (`FogOfWar.Lean`, the one engine
change), the camera, the model (tilted from the feet) and the silhouette guards see all move up to 0.45 m
sideways (less crouched); a sphere swept from his head stops it at a wall. The use key moved from E to F and the
blackjack from F to V (prompts, the lockpick's give-up, the F1 panel, docs).

**Mood lab roofs** (S, approved after leaning): two AssetGen templates, `roof_tiles` (roofs from above) and
`wood_ceiling` (ceilings from below); nine variants, all in the catalog with notes (four fail the seam test and say
so). Each roof slab of the mood lab is two layers: dark wooden shingles on top (`roof_tiles` 1003; a first slate read
as the walls' stone and was dropped), smoke-darkened planks with beams below (`wood_ceiling` 1002), the ceiling the
thief sees from the corridors. The renders add a roof shot under a test lamp. `docs/art/World.md` anchors the world
(medieval, rare practical magic, nature taking back abandoned places, early steam machinery as accents) and what
each surface is made of (roofs are roofing, never the walls' stone). No engine change.

**Perception: guards see the glow** (M, approved 2026-11-20): guards see the fog the player sees, glow included.
Contrast and threshold use the luminances the eye gets through the fog (`L_p' = L_p T1 + S1`, `L_b' = (L_b T2 + S2) T1
+ S1`): a thief against lamp-lit fog is a dark, readable silhouette, bright fog between a guard and the thief hides
him, dark fog changes little, no fog changes nothing (and costs nothing). The glow is integrated on the CPU
(`FogMedium::Integrate`, the phase and the unshadowed lamps' share shared with the shaders; the shader refactor
leaves the picture byte-identical) and a GPU test compares it with the froxel grid read back (2-5% where lit). Smoke
still only dims. F4 shows the new values and switches the model off to compare; `ai.visibility` returns them.
PerceptionLab has two playtest spots. 10 guards cost 0.035 ms a frame on an M1 Pro. Measured in the foggy levels:
PhysicsLab's guards now see the thief against its torch-lit haze at four of six spots where they did not before
(the owner decides whether to tune it). See docs/Perception.md, "Fog".

**PhysicsLab at night, its fog tuned** (S, the owner's decisions after the fog glow): the lab is lit like the other
levels (ambient 0.006, moon 0.08, sky map 0.12; it was about three times brighter, with no sense of darkness) and its
`FogScattering` is 0.25 (was the default 0.5). With the glow, the haze its torches lit gave the thief away within a
second or two at four of five places where its guards could not see him before; the owner chose a middle way: at
0.25 they make him out against it after 2.9-7.1 s (measured 0.5 / 0.3 / 0.25 / 0.22 / 0.15 with the fog glow
report). A level test checks one of the places.

**Perception: a lit body's own shading** (M, approved after the PhysicsLab playtest): a figure lit from the side
shows a bright and a dark side and is made out by it even against a background as bright as he is. Per visible
point, the body's two visible halves (a Lambert sphere, tabulated once; lights add as vectors, ambient lifts both)
give an own contrast, weighted by `Perception.SelfShading` (0.5) and a detail factor that fades it with distance;
each point counts the larger of it and the contrast with the background. Through the fog like everything else. A
side-lit thief against an equally bright wall: 0.8 s instead of 2.0 s; front-lit or dark: unchanged. In the demo
levels it changes little (report test). F4 and `ai.visibility` show it. See docs/Perception.md, "Self-shading".

**Agent playtester, package A: the bot, series and the report** (M, approved 2026-11-22): a deterministic bot plays
the thief along designed routes (walk, crouch, run, lean, wait, wait for a guard to walk off, take loot, put lamps
out, open and pick doors, reach the exit) through the same code as the keyboard: `Player.lua` reads every key and
mouse move through `self.controls`, the keyboard or the bot (a test checks the two give the same frame-by-frame
trace). `Tools/Playtest/playtest.py` plays many seeds headless in parallel and writes JSONL per run (state changes
with causes, reaction times at the threshold, footsteps heard, 10 Hz samples with `ai.visibility`, per-step margins)
and a Markdown report: success rate, who noticed the thief first, where and why, the narrowest margins,
luck-sensitive routes. The bot's timing jitter (0-2 s start, ±20% waits) has its own generator. `--playtest-out` and
Lua `playtest.record` are the only engine additions. Routes for PerceptionLab (the tool check: lit before the sentry
always detected, dark behind him never) and Stealth (baseline, the cellar, the hall dark and lit). 80 Stealth runs in
25 s on an M1 Pro. See docs/Playtest.md and the `penumbra-playtest` skill.

**Controls and the player's view** (S-M, approved 2026-11-23 after the owner's playtest of the playtester PR): a
small crosshair always at the screen centre (warm when F would do something); C toggles crouching (again to stand,
setting off at a run stands him up; `crouch_toggle` brings the held key back). The fog of war takes the camera's
frame as the view (`FogOfWar.ConeFromCamera`: no dark edges at the screen's sides; walls and corners still hide),
its eye follows a crouch at the camera's pace instead of in one frame (`EyeSpeed`), and the floor beyond something
lower than his eyes counts as seen (`SeeOverHeight`, up to the eye; crouched behind a crate it still is not). The
playtester's Stealth series is byte-identical before and after: guards and the thief behave as before. See
docs/FogOfWar.md.

**Lightning that lights only what it reaches** (S, approved 2026-11-23): the renderer has one directional shadow
map, and which light got it depended on the order of the level's entities. In Stealth the flash happened to get
it (the moon then shone through the roofs during each flash, faintly); in the other order the flash itself would
light every interior. Now the brightest directional light with `CastShadows` gets it
(`Scene::GetShadowedDirectionalLight`) and the other shadow casters are left out meanwhile, in the picture and
in perception alike: a flash lights the yard and what it reaches through doorways and windows, never a roofed room
(a GPU test in both orders, a perception test). The F4 panel's weather section strikes lightning, starts and ends
storms, and holds a flash up to 5 s (`WorldEvents.flash_hold`). The flash's white air outdoors is the volumetric
fog it lights (intensity 3 against the moon's 0.08), not light through walls.

**Lamps never light through walls** (M, approved 2026-11-23 after playing the lightning build: the room by the
Stealth spawn glowed from a torch behind its wall). Guards always saw walls block lamps (a ray per light) but the
renderer drew a lamp without a shadow map straight through walls: lamps with `CastShadows` off, and every lamp past
the 4 closest to the camera. Now the shadow maps (8 point, up from 4, and 8 spot) go to the lamps whose range
reaches the view, nearest first (`Renderer/ShadowSlots.h`); a lamp in view with no map left is left out of the
picture instead of shining through walls (F3 counts them). Every torch and hall lamp in Stealth casts shadows. A
GPU test puts a torch behind a room's wall with more nearer lamps than maps (the old code lit the floor to 0.76).

**Developer tools' UI** (M-L, approved 2026-11-23; brief `docs/research/DevToolsUI.md` approved 2026-11-24, before and
after pictures there): four PRs. **A. Sharpness and foundations** (done, #43): Retina framebuffer and per-monitor DPI, Roboto + Cousine
fonts, a render scale for the 3D picture, one UI size for the editor and runtime, layouts saved per user;
`--window-screenshot` saves the window with its UI. **B. The editor's layout** (done, #44): a default docked
layout on the first start and View → Reset layout (`ImGui/DockLayout.h`), the toolbar and frame time along the
top of the viewport, Console and Statistics as tabs. **C. The editor's panels** (done, #45): Properties in
registry order with labels, units and groups (declared in `VisitFields`), right-click menus (fields, components,
Hierarchy, Content, Console), Hierarchy badges, search and rename, Console filters. **D. The runtime's tools**
(#46): F4 in seven tabs with the inspector among them, F3 at the top centre, both clear
of the HUD and of each other (`Debug/ToolsLayout.h`), F4 remembers its place and size.

**Suspicion tempo near the threshold** (S, variant A approved 2026-11-25): suspicion rises by
`r_rise·(B − 1 + SuspicionFloor)` while the guard registers the thief (`Perception.SuspicionFloor`, 0.25), so a thief
barely made out is reacted to within seconds instead of half a minute (B 1.05: a mutter after 1.7 s instead of 10, the
alarm after 5 s instead of 30); a clearly seen one changes little (B 5: 0.35 s instead of 0.38). Playtester routes for
PhysicsLab (`Assets/Playtest/PhysicsLab`: the thief still against the torch-lit haze): the guard mutters after
1.4 s instead of 2.6-3.6 s and raises the alarm after 2.9 s instead of 4.8-5.2 s; crouched he still goes unnoticed. The
fog places of the earlier tuning: 1.2-4.2 s instead of 2.9-6.9 s. Stealth: the cellar route's two lucky escapes of 20
are gone, the baseline escapes 3 of 20 instead of 4. See docs/Perception.md, "Suspicion tempo".

**F1 Fog-free interiors** (S-M, brief approved 2026-11-26): `FogVolume.Mode` `Clear` keeps the level's fog out of a
room, fading in over `EdgeFade` at its sides, so in a doorway the fog creeps a metre in; fog from `Add` volumes stays
inside (a room can keep its own haze). One density for the screen and the guards (`FogMedium::ClearAt`,
`shaders/Fog.hlsl`), a GPU test compares the froxels with it. The Stealth hall and cellar have one each; their lit
hall is no longer full of glowing haze. Stealth playtest (20 seeds): the same outcomes on every route; a servant in
the lit hall makes the thief out a little sooner (B 5.6 instead of 3.5 in one seed). See docs/Fog.md, "Laying out an
interior".

**Materials for the first mission** (S, brief approved 2026-11-26): five new AssetGen templates (`planks`,
`plaster`, `stone_floor`, `ground`, `metal`) and their 20 variants in the texture catalog with notes (#49); the owner
chose nine for the game, now in `DemoProject/Assets/Textures` with their provenance: oak and tarred planks, lime plaster
and half-timbering, rusted iron, thatch (`roof_tiles_3001`, the first thatch that tiles), grey and wet flagstones,
beaten earth. The mood lab shows them on a sample wall south of the cloister (docs/art/mood/README.md, "Sample wall").
Fired clay tiles and brass still fail the seam test; brick comes later. No level is textured yet.

**The first mission's blockout** (2026-11-27): the whole route in grey boxes, from the tavern through the old town,
the church and its catacombs, a collapsed tunnel under the city wall, into the mayor's vineyard and his two-storey
manor, and back; playable, walked unseen by the playtester in 20 of 20 seeds (`Scenes/Mission1.pscene`, the menu's
second mission; [`research/MissionOneBlockout.md`](research/MissionOneBlockout.md): map, counts, frame times, what it
taught). On the way: doors fixed for storeys, half-turned leaves, passers-by and the household's own noise, the
alarm bell's reach, the exit's `remind`, the playtester at doors, street lanterns on arms with a lamp-clearance test.

**No lamp goes dark** (2026-11-27, after the owner's playtest of the blockout): 32 point shadow maps kept between
frames instead of 8 drawn every frame (a lamp's map is drawn again only when something in its reach moves), so a
street of lanterns is lit and the picture and the light gem agree under every lamp (a test with sixteen lamps).

**Materials, batch 2** (2026-11-27, the first package of the asset library): ten AssetGen templates (brick, dressed
stone, rock, ossuary, grass, wood panelling, wallpaper, rugs, ceramic tiles, polished wood), 22 of 30 variants in the
catalog; the owner took fourteen for the game, in `DemoProject/Assets/Textures` and on a second sample row in the mood
lab (docs/art/mood/README.md, "Sample wall, second batch"). Still missing: red damask and a checkerboard (regular
patterns fail the seam test most).

**AudioGen, package A: effects and ambience with a listening room** (2026-11-28, the owner's
brief [`research/AudioGenBrief.md`](research/AudioGenBrief.md)): `Tools/AudioGen` generates sound effects and
ambience loops on the Mac with Stable Audio 3 Small SFX (on the CPU: a 10 s clip in 3.9 s, 60 s in 8.8 s, 4.5 GB
at most), checks them (BS.1770 loudness, true peak, leading silence, mono for 3D effects, loop seams; a broken
file is rejected), plays a series in a local listening room where the owner accepts, rejects or asks for a change
with a note, and promotes accepted sounds to `Assets/Audio/Generated` with their provenance. `Scenes/Listening.pscene`
(now the audio lab) played them in place: a strip of seven floors, doors at 3, 10 and 25 m, wind or rain, a hearth, fog. The first cycle
is done: of 61 clips in three series the owner accepted 26 (footsteps on stone, wood, metal and gravel,
door shuts, an iron bolt, rain and fire loops), now in the game; two door creaks followed (2026-11-30), the wind goes round once more; Stable Audio 3 Medium won the trial against Small and is the default (Small stays as `--model small-sfx`). See `Tools/AudioGen/README.md`.

**The prop pipeline, part 1: PropGen and the first families** (2026-11-29):
`Tools/PropGen` builds props from one script per family (Python's standard library, no Blender needed yet):
boxes and lathes in metres with the pivot at the base, UVs on the generated board and iron sheets, three authored
LODs, collision boxes, provenance, checks (winding, pivot, budget, LODs, textures, staleness). 48 props in sixteen
families: crates, barrels, chests, tables, chairs, stools, benches, shelves, wine racks, plank doors, pottery,
buckets, candlesticks, and the architecture kit's first pieces: stone and plaster walls with doorways and
windows, timber posts and beams, stairs (12-1,032 triangles), shown in `Scenes/PropLab.pscene`. The engine now loads
a texture a `.glb` names by file once for every model using it. See `Tools/PropGen/README.md`.

**The asset library** (2026-11-29, the owner's idea of 2026-11-28):
`Tools/AssetLibrary` lists every texture, prop, sound and model on one local page (previews, engine thumbnails of the
props, players, where each is used) with the owner's decision on each: candidate, accepted, change (a note, links
welcome), archived. Decisions live in `docs/assets/decisions.json` for every agent; sound candidates' decisions
also reach AudioGen's feedback. Agents choose assets for levels from it (skill `penumbra-asset-library`). See `Tools/AssetLibrary/README.md`.

**The audio lab** (2026-12-01, the owner's idea of 2026-11-30): `Scenes/AudioLab.pscene` replaces the listening
scene: every floor to walk, run and drop onto from a ledge, a wall of doors each playing its own variant, the far
doors, a hearth, and an in-game panel (Tab: ambience, any clip at a chosen distance and side, AudioGen's candidates
through `Tools/AudioGen/lab.py`). `ui.mouse()`, `ui.mark()` and `ui.text_width()` for clickable panels;
`Scripts/Lab/LabUI.lua`. See `docs/AudioLab.md`. With it: drives (`PenumbraRuntime --drive`: keys, taps, clicks by
widget name, checks; AGENTS.md rule 7); the HUD font is Roboto from a distance field (sharp at any size, Polish
letters included) instead of stb_easy_font; a click that goes down and up within one frame is no longer lost;
AudioGen cleans its clips (high-pass, de-click, a spectral gate for effects) and uses Stable Audio 3 Medium by
default; carpet, grass and moss share seven generated soft steps, the owner's first verdict made in the lab.

**The characters, part 1** (2026-12-01, the owner chose Quaternius over MakeHuman after a mock-up of both): KayKit's
chibi characters are replaced by Quaternius's free CC0 packs, built in Blender by `Tools/ImportCharacters.py`:
`Thief.glb` (the ranger's outfit in charcoal, hooded) and `Male.glb` (the watch's livery with a pauldron and a hood, the
peasant's clothes, three hair styles) on one 65-joint rig with Unreal's names, 1.8 m tall, 36 clips from the
Universal Animation Library under the game's names (three authored: `Look_Around`, `Death_Pose` and `Run`, the jog
with a shorter stride). The thief walks (1.6 m/s), runs (Shift, 3 m/s, louder) and sprints (Alt + Shift, 5 m/s, the
jog, loudest); drives hold keys together (`"LeftShift+W"`). Scripts play
moving clips at their measured ground speed (`Scripts/AI/Clips.lua`); the ragdoll knows Unreal's bone names as well
as Blender's; the character lab (`Scenes/CharacterLab.pscene`, `docs/CharacterLab.md`) with a drive. Perception
needed no retuning: the playtester's Stealth and Mission 1 series came out the same before and after.

## In progress

**Two players over the network, a prototype** (branch `feature/pvp-network`, not merged; `docs/Multiplayer.md`). Steps 1 and 2: the
server that decides, moving, the mouse as in the game for one; the round's rules (sword and wounds, blackjack, ordered targets, small loot, stashes,
exits, two rounds with the roles swapped) on a test map of nine rooms; bots that play whole matches; a window for either role.
Step 3: a dark map with torches and lamps to put out, characters who go truly black in the dark, the thief's light gauge, and a rival who is
in the messages only when the character could see him; the fog of war of the game for one, for both roles; light off the walls and through the doorways (`RoomComponent::Open`); sound by the guards' own hearing, told by direction and loudness and never by place.
Step 4: doors, leaning and jumping as in the game for one, from code both games use (`Scripts/Shared`, `docs/Multiplayer.md`, "Shared code";
`Tools/Playtest/same.py` shows the game for one unchanged). Then the picture, level with the game for one: the map dressed in the manor's walls, joinery and
furniture, softer and wider light, the moon at the windows, fires and candles to put out, laid tables, a lit chandelier and a thin haze, one number for how bright it is (`exposure` in `Rules.lua`), a light gauge that glows like a bulb, no waiting at a round's start in test play, rooms of different heights, no outline round one's own character. Then light as something to fight over (the owner, 2027-01-01): the guard's oil lamp, which takes the hand his sword needs
and has to be filled, and the thief's crossbow with four water bolts; then locks, which the guard turns with his keys and the thief picks, and the thief's flash grenade; and a second map, a house of thirteen rooms in its garden (`duel.py` plays in it; `--map lab` is the first one); and a shop before the round, 100 coins each. The server also builds by itself, without window, graphics or sound (`PenumbraServer`; on the Mac and on Linux), asks for a match code, limits strangers' packets and keeps the place of a player whose connection is gone (docs/Multiplayer.md, "On the internet"; encryption is proposed there, not built). Waiting for the owner: whether a bolt puts out the guard's lamp, whether the shared code goes to main, how it plays, and whether a blow is judged by what
the striker saw (provisionally yes, 0.2 s at most). Then a lobby and people playing over
the internet.

**How the characters move** (merged into `feature/pvp-network` on 2027-01-01, the owner having seen it; the owner, 2026-12-31: legs
too fast for the speed, no weight). A picture only: speeds, noises, perception and the network are as they were. `ImportCharacters.py`
measures a gait by its feet on the ground and makes `Run`, `Jog` and `Sprint` anew (longer contact, less bounce);
`Scripts/Shared/Locomotion.lua` gives every character people's own rhythm of steps at a speed, the rest being the length of the
stride; the engine fits the legs by IK and holds a foot where it stands (`Animation/Stride.h`), keeps gaits in step through a
crossfade and leans the trunk into starts, stops and turns. In the duel the footsteps heard follow
the feet (`Pvp/Steps.lua`); in the game for one not yet (it changes how often guards hear them). Waiting for the owner: that, and whether
starting and stopping should take time (changes the game).

**The characters, part 2**, one PR each in the owner's order (2026-12-02): A. the engine hangs an entity on a bone
(`BoneAttachment`, `anim.attach/detach/bones/bone_transform`, the skeleton posed once per animator state for
skinning and attachments alike; the character lab's stand-in props): done (#60). B. the props in the hands: done
(#61). PropGen's held props (`weapon`: crossbow, blackjack, sword, sword in its scabbard; `lantern`: horn panes that
glow), pivoted at the grip; sockets (`SOCKETS` in `BuildDemoProject.py`, `Scripts/AI/Sockets.lua`, `Props.lua`); an
Animator layer (one clip over one bone's subtree, fading in and out: the watchman's arm holds his lantern up, the
thief's upper body holds the aim while he walks, the crossbow moving from his back into his hand); `FollowRotation`
off hangs a lantern plumb; a knocked-out guard drops his lantern, lit. C. colour variants of one file: done in this
PR. The importer reads glTF `KHR_materials_variants` (`MeshData::Variants`, a material per variant on each submesh),
`MeshComponent.Variant` picks one (renderer, editor dropdown, Lua `mesh.variants/set_variant/variant`);
`ImportCharacters.py` gives `Male.glb` three colourings (Red, Green, Grey: the livery, the peasant's shirt and the hair
recoloured in Blender, added to the file by `add_material_variants`, +1.2 MB); the character lab's Colours tab. Next:
D. the female peasant and more faces for townsfolk, E. armour and hats made in Blender, F. LODs, only if a measurement
asks for them. D1, faces: done in this PR, the owner's choice of real face shapes (2026-12-02; the free pack has
one male and one female head). The engine reads glTF morph targets (`MeshData::Morphs`, one shape per name across a
file's parts, sparse accessors too) and `MeshComponent.Shapes` blends them in (bind-pose vertices morphed on the CPU when
the weights change, then skinned on the GPU as before; Lua `mesh.shapes/set_shape/shape`); `ImportCharacters.py` gives
both files nine face shapes (offset fields around the head's landmarks, the beard and hood following); `FACES` in
`BuildDemoProject.py` casts a face per character by name; the character lab's Faces tab. Next: D2, the female peasant
(Female.glb: the outfit, the female head with the same shapes, long hair and buns, the colourings) for townsfolk.
D2, the female peasant: done in this PR. `ImportCharacters.py` builds `Female.glb` (the peasant's dress, the female head
with its brows and the nine face shapes, `Hair_Buns`, `Hair_Long`, `Hair_BuzzedFemale`; the variants Red, Green, Grey
like `Male.glb`'s, the shirt and the hair; 7.1 MB, 26,000 triangles); `BuildDemoProject.py`'s `MAID` and `TOWNSWOMAN`:
the mission's maid and a woman at the tavern; the character lab's fifth figure.
E, the wardrobe (the owner, 2026-12-03: other hair styles, more clothes, cloaks, hoods; widened from "armour and
hats"). No other free CC0 pack fits the rig (Quaternius's free packs are all in use; his other outfits are paid), so
what is new is modelled by script in Blender and skinned to the same skeleton. In parts, one PR each:
E1 (S-M) what the free packs already hold: the female ranger's outfit and hood in `Female.glb`, hoods on townsfolk,
and a Wardrobe tab in the character lab that dresses any figure from its file's parts (done in this PR: `Female.glb`
10.3 MB with the outfit; `WARDROBE` looks in `BuildDemoProject.py`, written to `Scripts/AI/Wardrobe.lua`; a hooded
townsman at the tavern). From the owner's look at E1 (2026-12-03), next, before E2: the thief in dark, earthy
colours (umber cloth, dulled leather, a black hood) and a black cloak to below the knees, modelled by script and
skinned to the spine, clavicles, pelvis and thighs (done, #67: the cloak 8,400 triangles, `Thief.glb` 5.9 MB; the
thief's looks with and without it in the Wardrobe tab); then the thief seen as he is dressed (below, S); then the
maid in an ankle-length dress with bare hands instead of the peasant's gloves (M; done in this PR: after the owner's photo
(2026-12-04): a green linen dress to mid-calf with a trimmed V neck over a cream underdress to the ankles, a rust cord
belt, a brown braid over the shoulder, bare hands and fairer skin; the bodice and sleeves copies of the female body, the
skirts, belt and braid modelled by script and skinned to the pelvis and thighs; the gloves split off the sleeves into
`Peasant_Gloves`, the female body's hands as `Hands`; `Female.glb` 78,200 triangles, 11.7 MB; townswomen keep the
gloves and leggings; #70). Then the woman in white after the owner's photo 2 (M, approved 2026-12-04; done,
#71): a loose white blouse with full sleeves (copies of the female body), a long black skirt under a black sash, long
wavy chestnut hair (the pack's long hair recoloured and a curtain of waves down the back), a sixth figure in the
character lab and a Wardrobe look; `Female.glb` 97,300 triangles, 12.8 MB. Then the character gallery (M, approved
2026-12-04; done, #72): the cast of the levels in one list (`CAST` in `BuildDemoProject.py`, `Scripts/AI/Cast.lua`,
`docs/art/characters/cast.json`) with free-form attributes per character; a Characters kind in the asset library with
engine pictures from four sides taken in a studio scene (`CharacterStudio`) and the owner's decisions; a second row in
the character lab and a Cast tab that steps up to each one. Then E2, headwear (the owner chose it, 2026-12-05; done,
#73): a broad felt hat, a red wool cap and the watch's kettle helmet (`Male.glb`; the hat and the cap also in
`Female.glb`), turned round each file's own head and hair by `ImportCharacters.py`, rigid on the head bone, the hair
under them trimmed (`Hair_Under_<style>`); the watchmen wear the helmet (the sergeant keeps his hood), the cook, the
servants and the innkeeper the cap, a townsman in a felt hat joins the cast; Wardrobe looks for each; `Male.glb` +5,500
triangles. Then the forest witch after the owner's photo 3 (the owner asked for the best the engine can do today,
2026-12-05; done in this PR): her own file (`Witch.glb`, 53,900 triangles, 6.6 MB): an olive dress with burlap cuffs, a long skirt under
a ragged overskirt, a dark shawl, a deep grey-green hood open round the face, a rust scarf knotted in front, grey hair,
pale skin with lines of age painted into it by script, a crone's face (`crone`, never handed to extras); a PropGen
staff (`staff_witch`: a knotted shaft, a brass lantern with a glowing horn orb) carried upright in the right hand, a
warm point light in its orb. In the cast and the gallery, not in a level yet. Then E3 armour (the owner, 2026-12-05;
done in this PR): the watchmen wear a quilted ochre gambeson in place of the tunic (`Armour_Gambeson`: the livery's
body and sleeves to the elbows pushed out, thicker at the collar and the skirts, quilted diamonds), the sergeant a
matte steel breastplate over his (`Armour_Breastplate`: a smooth shell round the chest and the back, a ridge down the
front, the lower edge flared, skinned as the torso under it); a test poses both in every clip (36 clips, three moments each): the gambeson
never sinks into the livery; under the plate the torso folds in by up to 2 cm only bent double in the sword's cut and
a throw, fewer than one sample in a thousand; `Male.glb` +7,750 triangles (61,200). Then E4 cloaks (the owner,
2026-12-05; done in this PR): the thief's cloak builder made general and better, and a cloak in `Male.glb` (brown wool)
and `Female.glb` (moss-grey wool), shaped round either outfit, worn by the hooded townsfolk out at night. The builder
no longer sinks into the shoulders (its outline smoothed but never inside the figure) and below the hips follows the
thighs more (0.85 instead of 0.5, each side its own thigh). A test poses every cloak in every clip and measures the body
under it against its inner sheet: no cloth simulation, so a knee or a calf swung back hard (a throw, a climb, a sprint)
passes through for a moment, fewer than one sample in four hundred (the thief's cloak 0.12%, was 0.43%; the man's
0.16%, the woman's 0.10%). The thief's mean albedo moves from 0.03169 to 0.03173. `Male.glb` and `Female.glb` +8,400
triangles each. Then E5 hair (the owner, 2026-12-05; done in this PR, which closes E): a braid down the back and a
ponytail in `Female.glb`, a ponytail and a tonsure in `Male.glb`, modelled by script. The tails grow from the pack's
drawn-back styles (`Hair_BuzzedFemale`, `Hair_Buzzed`): a leather band where they are tied, the ponytail an oval tube
full below the band and tapering, the braid three strands crossing round its middle with a band and a short tuft at
the end. They hang straight from the tie and rest on the back of whatever the outfits wear, and are skinned as what
they lie on (the head, the neck, the spine, the clavicles; never an arm), so in every clip they sink into the tunic
or the jerkin in fewer than one sample in forty, never by 2.5 cm (the ponytails into the tunic not at all). They
are drawn with their cap's material, so the colourings dye them with the hair. The tonsure is the short crop with a
patch about 10 cm across shaved off the crown. In the cast: a lay brother and a townswoman with a braid; Wardrobe
looks for the ponytails. `Male.glb` +1,770 triangles, `Female.glb` +3,060. Without hair simulation the tails swing
with the head and the back, never on their own.

**The thief seen as he is dressed** (S, approved 2026-12-03, done, #68; before the maid's dress): guards weigh the
thief against what is behind him, but his clothing is one fixed number (`PerceptionTarget.Reflectance` 0.25, a
mid-grey) that #67's darker outfit did not change. The owner wants the realistic version, a choice for the player:
which wall to stand against, so that against some walls he is too little visible for a guard to make him out. So:
measure the outfit's mean albedo from `Thief.glb`'s textures (linear, weighted by the area each part covers as a
guard sees him) and set the thief's reflectance from it in every level; a check that the number follows the file
(a test that fails when the outfit's colours change and the number does not). Consequences to show the owner with
the playtester (`Stealth`, `Mission1`, `PerceptionLab`, before and after on the same seeds): a darker thief blends into
dark wood and shadowed stone and stands out against plaster, lit walls and the sky; Mission1's most common wall
(stone, albedo 0.19) is about as bright as today's 0.25 thief, so it may hide him less once he is darker. If the
measured number makes the game much harder, the owner picks: the cloak's darkness (black against dark grey-brown
wool) or the levels' walls, not a number that disagrees with what is drawn. Out of scope: per-point reflectance
(cloak, face, hands apart). The owner (2026-12-03): textured walls are coming, so walls count as drawn too: a
texture's mean colour (`TextureData::MeanColor`) and a mesh's parts by area (`AlbedoCache`). Done: the thief measures
0.032 in his cloak (black wool's real albedo, after a first cloak darker than coal, 0.022, failed the back lanes 20/20),
0.031 without it; Stealth's baseline 1/20 → 20/20, Mission1's back lanes 20/20 → 19/20 (suspicion at the ledger in the
lit library); the walls alone change nothing (`docs/Perception.md`, "Dressed as drawn"). Then the sight lab (M, the owner,
2026-12-03: a corridor with one guard and at its end a wall pale or dark, lit or not; done in this PR): `SightLab`, twelve
corridors side by side, the thief's mark 9 m in front of each guard and the wall 2 m behind it (plaster, dark wood,
stone; unlit, the wall lit, the thief lit, both; a lit doorway; lit mist), a panel that puts the thief on a mark, the
guard's numbers live and the view through his eyes, a playtest route per corridor standing and crouched
(`docs/SightLab.md`). E2 (S-M) headwear: a felt hat,
a cap, a kettle helmet for the watch, on the head bone, the hair under them trimmed; E3 (M) armour: a breastplate or
a gambeson over the livery, checked in every clip for clipping; E4 (M) cloaks skinned to the spine and the thighs,
which move with the body but do not flutter (cloth simulation is a package of its own, L, not planned); E5 (M, the
quality is the risk) new hair styles: a braid, a ponytail, a tonsure.

**From the owner's play of part B** (2026-12-02), approved; the order decided with it:
1. **The crossbow's feel**: done in this PR. A reload after each shot (`reload_time`, 2.5 s; a bar under the
   bolt's name, no shot until it fills, a quiet click when it does); a plain bolt (key 1; the specials move to 2-5)
   that wounds (35 of a guard's 100, the third kills) and alarms; one shot sound for every bolt and the bolts told
   apart by their impact: the plain bolt by what it strikes (metal, wood, stone), the water, fire, gas and moss
   bolts by their glass vials bursting. The local model's tries were too poor, so the owner chose ElevenLabs
   (`Tools/AudioGen/eleven.py`, his Free plan: non-commercial, these sounds need a paid licence or a replacement
   before release). Drives hold mouse buttons (`MouseRight`).
2. **The gas bolt's mist** (M), after part 2 (C-F): a soft greenish cloud with no visible edge instead of the
   translucent sphere. A FogVolume grows a sphere shape, a tint of its own and a density that fades over its
   lifetime (`Scene/FogUtils.h` and the fog shaders together, both backends), the gas cloud uses it, and the
   perception's smoke (`SmokeVolume`) follows the same density, so guards see through it what the player sees.
   Risk: the tint is new to the fog's lighting (one colour per volume in the froxel pass). Done in this PR: a
   FogVolume's `Shape` (`Sphere`: an ellipsoid thinning along a smoothstep, no edge), `Color` (tints the light its fog
   sends, each volume's share of a froxel in its own colour), `Glow` (its own light, seen in the dark) and `Lifetime`
   (fades in over 0.5 s, thins over its last third, destroyed at the end), in `FogUtils` and the fog shaders together;
   the gas cloud is a 2.5 x 1.8 x 2.5 m pale green sphere of fog (density 0.6: as much as the old smoke through its
   middle) with no mesh, so the guards see it through `FogMedium`, glow included. Smoke and steam keep `SmokeVolume`,
   now fading in and out the same way for the eye and the guards (`FogLifetimeFade`; the guards' smoke had no
   fade-in). A drive (`DemoProject/Drives/GasMist.jsonl`) shoots one in the Stealth level.

**The prop pipeline, part 2** (the owner, 2026-12-06), one PR each in this order: R1 (S-M) the doors on the levels'
doorways; R2 (M-L) the rest of the architecture kit (floors, roof pieces, arches and vaults, columns, fences), the first
family built in Blender (4.5 LTS, already on the Mac for the characters, run headless by the family's script); R3 (M)
clutter (books and bookcases, plates, cups, jugs, bottles, candles, cutlery, baskets, tools; CC0 pieces only with the
owner's approval of each download); R4 (M) beds and cloth (frames, mattresses, blankets, pillows, a tablecloth, sacks,
curtains; soft shapes modelled, no cloth simulation). The official Blender MCP (Blender 5.1 or newer, a new install)
waits until a family needs tuning by eye with the owner watching: it drives the same `bpy` as the scripts, so it makes
no better models, and what is worked out in it has to go back into a script anyway. R1 done in this PR: the 42 hinged
doors of Stealth, Mission 1, the audio lab and the cloister (and the mood lab) are PropGen's plank doors instead of
grey slabs, fitted to their leaves (`door_variant`: three new variants, `inner`, `inner_dark` for locked doors and
`inner_back` for a pair's second leaf, its front on the other side so both leaves show their straps together), hung
in the leaf's old 8 cm slab, which keeps the collision and takes the boards' drawn colour; a test checks every door of
every level. The playtester showed why the slab stays: with the model's own collision box (half a centimetre thicker)
Mission 1's back lanes went from 19/20 to 0/20, a lamp's shadow ray grazing the church door's edge 127 s in and the
run diverging from there. With the slab it is 19/20 again; the route's margin is that thin. R2 done: six families of the architecture kit,
the first three built in Blender 4.5 through PropGen (`ENGINE = "blender"`: Blender runs once per family without a
window and hands back faces, which PropGen writes and checks like every other prop; without Blender, in CI, their
scripts' hash is checked): arches (round, pointed, a wide passage; dressed voussoirs and quoins with bevelled edges in
rubble walls), barrel vaults (plain, with a dressed rib, the crypt's narrower one) and columns (round, crypt, a
chamfered pier); and in the kit floors (boards, flags, cobbles, tiles), roof pieces (a shingled slope on rafters, the
ridge, a half-timbered gable) and fences (pickets, post and rail, an iron railing, the vineyard's trellis). Five new
material sheets in `config.json` (dressed stone, flags, cobbles, tiles, shingles). The prop lab's architecture court
puts them together (a roof from its pieces, a vault on two walls); a test walks through the round arch. The levels
use them when their places are dressed (MissionOne.md), not in this PR. R3 done: the clutter, all from scripts with no download (the owner's
choice): books (standing, lying, a stack, open), bookcases filled with books of mixed sizes and dyes, pewter
tableware and a wooden trencher, corked bottles of dark glass, candles (a stub, a cluster, a chamberstick), cutlery,
willow baskets built in Blender (round with a handle, laundry, bread; rods swept as tubes) and yard tools (broom,
spade, pitchfork, hoe). Plain-colour materials for leather, paper, pewter, glass, wicker and straw. The prop lab's
clutter corner lays a feast table with them; a test checks a plate lies on it. R4 done, which finishes props part 2:
beds and cloth built in Blender in their resting shape (no cloth simulation), with new kit pieces for stuffed shapes
(`cushion`) and cloth laid over a top and falling in folds (`drape`): beds (a plank bed, a grand bed with a
footboard and two pillows, a straw pallet; mattress, blanket over it, pillows with a hollow), tablecloths fitted to
the feast and kitchen tables falling to the floor over their long sides, a folded blanket, a pillow, a rug, sacks
(tied grain and flour, an open one with grain) and curtains (a window's, one tied back, a sacking doorway's).
Plain-colour linen, ticking, wool, sacking and velvet. The prop lab's bedchamber puts them together; a test checks
the grand bed is solid up to its mattress.

**The tavern, the first showcase place** (the owner, 2026-12-16; approved with its brief,
[`research/TavernBrief.md`](research/TavernBrief.md)): one room, the main hall only, at night by candles and torches,
a stout barmaid behind the bar, customers at tables, tavern music, a steam-driven still and a huge keg; the best the
engine can show. Three PRs: the concept art and the barmaid's stout body (done: `concept_tavern`; the
`Body_Stout` shape in `Male.glb` and `Female.glb`, the barmaid in the cast), the tavern's props (done:
PropGen's `bar`, `cask`, `tankard`, `sconce`, `still` and `stove` families, the prop lab's tavern corner), the scene
(done in this PR: `Scenes/Tavern.pscene`, its murmur from AudioGen, `Drives/Tavern.jsonl`, `docs/art/tavern/`;
rubble-stone walls, chairs at the small tables, hooded customers without cloaks after the owner's first look). Its
music waits for the owner's verdict on a darker series (2026-12-17: folk, lower, the start of the first series' seed
1003 to his taste).

**The street outside the tavern** (the owner, 2026-12-19; approved with its brief,
[`research/StreetBrief.md`](research/StreetBrief.md)): its own scene, joined to the tavern by its door; night, fog,
wet after rain. The concept art (`concept_street`, chosen by the agent on the owner's word) and the scene are done in
PR #112: `Scenes/Street.pscene`, a cobbled lane between stone ground floors under jettied half-timbered storeys
(PropGen's new `timber` family), the tavern's boar sign and wall lanterns on iron arms (`bracket`), the church's
tower in the fog at the lane's north end, an archway at its south end. `Scripts/World/Passage.lua` (F at a door loads
another scene and names where the thief comes out) and `Arrival.lua` (there he stands); `Drives/Street.jsonl` walks
the lane and goes in and out of the tavern. Wet surfaces (engine): done in PR #113 (`Environment.Wetness`,
`PuddleLevel`; `docs/Rendering.md`, "Wet surfaces"; the guards see the darkening). The street's dressing: done in this
PR (`street_dressing` in `Tools/BuildDemoProject.py`): casks and crates at the houses' feet, a rain barrel and a
washtub, washing hung across the lane, three upper windows still lit; the floor under the ground floors' doorways (the
pale strips at the thresholds were the fog seen under the doors). Closer to the concept (the owner, 2026-12-19: "make
it look as close to the concept art as you can; a guard may walk the street, but the street is neutral ground"): houses
turning steep gables to the lane (roof `gable_steep`, `slope_steep`, `ridge_steep`), boarded storeys among the
plastered ones (timber `upper_boards_*`), weathered plaster (`plaster_old`), smaller rubble stones (wall `rubble_*`),
chimneys, rain pipes, flagstone pavements with a kerb, weeds and straw (PropGen's new `weeds` family), bunting across
the lane, brighter lanterns, a bench and a slate by the tavern's door, the church's tower with pinnacles on the lane's
axis; a watchman with a lantern walks the lane (`Scripts/World/Watchman.lua`: no Perception, he only says good
evening). The frame on the Mac (M1 Pro, 1600x900): 9.8 ms before, 10.4 ms after. Ivy and plants (the owner, 2026-12-19): ivy up four ground floors (PropGen
`ivy`), pots and half casks of shrubs by doors and window boxes under three windows (`planter`). Shutters (the owner, 2026-12-19): ledged board leaves by fifteen
windows (PropGen `shutter`), folded back by the lit and the tavern's, closed over sleeping rooms, one hanging askew.

## Known bugs

**Player character jitters** (reported in a playtest after PR #22, not reproduced yet): after a while of
play the thief starts to shake. It began after several gas arrows, carrying unconscious guards' bodies a few
times and walking over them. Trigger not narrowed down; the owner will narrow it before we fix it. Suspects
to check then: the character controller fighting ragdoll bodies it stands on or pushes, and the camera
following a body the character collides with.

## Next

**The asset library before dressing the map** (the owner, 2026-11-27): materials, 3D props, characters, sound
and music generated into the repository's catalogs first; the mission's places are built from them afterwards.

### The goal: the first mission (the owner, 2026-11-26)

One playable mission on one map, with full graphics, 2D and 3D art and sound: from a street and a tavern, through
the city's lantern-lit streets, the church, its catacombs and a collapsed tunnel, into the mayor's vineyard and manor
(kitchen, bathrooms, a drawing room with a fireplace, two staircases, the bedroom and the library upstairs). The
thief leaves hidden in the cart of the feast's leftovers, which a guard pushes out of the grounds when the kitchen
bell rings (Manuel the head cook's note tells how), or back through the vineyard when no guard is left. What it
needs, the owner's decisions and the order of packages: [`research/MissionOne.md`](research/MissionOne.md). Still
open: the main loot, the lord's title, and Blender MCP beside the scripts (decided when the prop pipeline starts).

**Sound comes once the mission's world stands**: AudioGen package A (effects and ambience with a listening room) is
approved with the owner's brief, [`research/AudioGenBrief.md`](research/AudioGenBrief.md); B (music) and C (voices)
follow it.

### Priority order (redone for the first mission, 2026-11-26)

Each package still needs its own brief and the owner's approval before it starts. The first mission comes first
(`research/MissionOne.md`, "Order"); the earlier list follows it.

0. **The vertical slice first** (the owner, 2026-12-22): the first mission made shorter, tavern, street, catacombs, manor,
   away in the leftovers cart, each with its final look, before anything else in this list. Eight packages, their order
   and state: [`research/VerticalSlice.md`](research/VerticalSlice.md). Package 1, done: the finished tavern and street
   are in the mission, three scenes joined by doors, the mission going with the thief. Package 2, done: the way out in the leftovers cart
   (the bell, the hiding place, the guard who pushes it out) and two keys. Package 3, done: checkpoints
   (the garden, the house, the ledger). Package 4, done: the catacombs' final look. Package 5, done: the manor's
   kitchen, dining hall, hall and yard. Beside them, done: the crypt as a trial of a richer picture (wet joints, near
   candlelight, a place's own look, stones with real relief; `VerticalSlice.md`, "The crypt again"), from which the owner
   decides what the other places get. Next, in the order the owner approved on 2026-12-27: the crypt's look carried over
   to the whole slice ("The crypt's look everywhere" below), package 6 in it (6a, the library and the story's end: done).
   Voices (AudioGen C) may be tried after package 6. The image-quality package before it:
   **right after the tavern, the image-quality package** (the owner approved it on 2026-12-17, from his look at
   the tavern: lit edges look unnatural, corners need dirt and shade, the brass rail shimmers), one PR each, in this
   order, each judged on the tavern and the mission's scenes:
   1. **Ambient occlusion for every light** (S): done with the tavern (the owner made it the priority, 2026-12-17):
      SSAO in two scales (`SSAORadius`, `SSAOFineRadius`) that also dims the lamps' light (`SSAODirect`, 0.5 by
      default, 0.85 in the tavern) and specular anti-aliasing for thin metal (the normal's spread over a pixel widens
      the highlight).
   2. **Room grime** (S): darker, dirtier bands where a `Room`'s walls meet its floor, its ceiling and each other,
      from the room's own extents (`RoomComponent::Grime`, `GrimeReach`; the guards see it too). Done, on in the
      tavern; the other interiors get it with their own pass.
   3. **Bounce light in rooms** (M): done. `RoomComponent::Bounce`, the room's reflectance: its lamps' flux comes
      back as an even fill (`RoomUtils` `FillAt`), darkened in creases by SSAO; perception adds the same fill (rule 5).
      Off by default, so no level the playtester measures changes; on in the tavern at 0.15, +0.2 ms of GPU time.
   4. **Temporal anti-aliasing** (L): jittered frames blended with reprojection; smooths edges and the shadow and
      AO noise; risk of smearing on fast motion, tuned on the drives. First step done: edge smoothing after the tone
      curve (`docs/Rendering.md`, 0.12 ms, nothing smears); the temporal part (shimmer of thin detail in motion) stays.
   5. **Decals** (M): done. `DecalComponent`, a box that lays a colour over what is drawn in it, broken up by a fixed
      noise, wet if asked; the guards see the colour too. In the tavern: soot over every torch and the hearth, ale
      spilt before the bar and under the tables, the path worn from the door; +0.2 ms (each draw lists its decals).
   6. **Smoother character heads** (S-M): done. `Tools/ImportCharacters.py` subdivides the face once before its
      shapes and exports the shapes' normals: no flat cheek, a softer nape and jaw; about 14,000 triangles a character.
   Then, approved by the owner on 2026-12-17 (from "is this the most the engine can do?"), in this order:
   7. **Parallax occlusion mapping** (M): done. `MaterialComponent::Parallax`; the height is the red channel of
      AssetGen's metallic/roughness texture (`bake_height.py` for the materials made before). On the tavern's stone and
      boards (about 0.5 ms; within 9 m). Self-shadowing in the hollows is left out (a ray per lamp per pixel).
   8. **Contact shadows** (S-M): done. A pass of its own at half resolution marches 25 cm through the prepass's depth
      towards each pixel's strongest lamp (`ContactShadow.hlsl`; `ContactShadowLength`, `ContactShadowDistance`), so
      chair legs, crates and brackets stand on what holds them under any lamp, not only those with shadow maps.
      Characters cast them but take none. On by default; about +0.3-0.6 ms on the Mac at 1600x900 (marching inside
      the lit shader cost 1-1.5 ms, even switched off). Perception does not see them (`Perception.md`).
   9. **Flames sway their light** (S): tried and dropped (2026-12-20). Swaying the light 3-6 cm with its shadow map
      kept at the resting place cost 0.1 ms and barely showed (near a lamp the falloff is flat; only contact shadows
      moved). Redrawing the maps as the flames sway showed it, but cost 2.6 ms for the tavern's six shadowed flames
      (0.8 ms for the hearth alone), and the soft shadows blurred the few centimetres away.
   10. **Colour grading** (S): done. `EnvironmentComponent` `ShadowTint`, `HighlightTint`, `Saturation`, `Contrast`,
       `Vignette`, `Grain`, after the ACES curve; on in the tavern (cool shadows, warm light, soft vignette), free.
   Discussed, not yet ordered: eye adaptation (S-M), wrap lighting for skin (S), material blending at joins (M),
   baked lightmaps with bounce light (L; lamps that go out complicate it).
   Then, approved by the owner on 2026-12-19 (from "what else makes the street look better, and gives other places a
   better start without costing the frame?"), in this order:
   11. **Street decals** (S): soot over the lanterns, damp under the windows, mud before the doors, splashes under
       the rain pipes (`street_decals`). Done; at night under fog they are subtle (mud reads best), +0.1-0.2 ms.
   12. Contact shadows (8 above, done), then flames sway their light (9 above, dropped).
   13. **Environment presets** (S): done. `Penumbra/presets/EnvironmentPresets.json`, built into the engine and read by
       `BuildDemoProject.py`: `NightStreetAfterRain` and `CandleLitInterior` (the street's and the tavern's, which now
       use them), `Cellar`, `Church`; each says what goes with it (moon, rooms' bounce and grime). The editor's
       Environment menu and `environment.apply_preset` apply one (the sky map stays). Free at run time.
   14. **A facade dressing kit** (S-M): done. `Tools/PropGen/propgen/facade.py`: shutters, window boxes, plants by the
       doors, ivy, rain pipes and weeds from a row of fronts' plan by rules (nothing before a door or over another's
       window, open shutters only where the wall allows, a lit window never shut, ivy clear of lanterns and on one
       house) and a seed. The street is dressed by it (the hand-placed ivy had grown over a lantern).
   15. **Per-copy variation** (S-M): done. `MeshComponent::Variation`: each copy of a prop a little lighter or darker,
       warmer or cooler, seeded by its place (`Scene/VariationUtils.h`), still one instanced draw; the guards read the
       shade as drawn. The tavern's and the street's props vary by family (`PROP_VARIATION`). No measurable cost.
   16. **A frame budget per scene** (S): done. A drive's `budget` step: the medians of the frame time, the GPU time
       (in a window on a real GPU) and the draw calls (every run, CTest too) within the scene's limits; the street
       (13 ms, 14 ms GPU, 900 draws) and the tavern (20, 19, 2100) have theirs. Props under 15 cm cast no shadow map
       shadow by default: about 80 draws fewer in the tavern, the same time (its lamps' shadow maps are cached).
   17. **The picture beyond the M1 Pro** (the owner, 2026-12-20: "Przyjmij RTX 3060"; the plan approved the same day):
       the game targets an RTX 3060 at 1080p for High at 60 fps (about 23 ms of the M1 Pro's GPU at 1600 x 900); the
       M1 Pro plays Medium at 60. In this order:
       a. **Quality levels** (S-M): done. Low, Medium, High, Ultra (`Renderer/RenderQuality.h`): shadow maps, the sun's
          reach, the fog's grid; the user's setting, the panel, `--quality`; drives budget Medium and High.
       b. **Temporal anti-aliasing with upscaling** (M): no more shimmer of thin detail; the picture drawn at fewer
          pixels and brought up to the screen's frees the GPU for the rest. The anti-aliasing: done (jitter, motion
          vectors, a clipped history, the fire drawn over it; Medium and up, `docs/Rendering.md`). The
          upscaling: done (Medium draws the scene at 75% of each side: 4 ms of GPU less in the tavern, 3 ms in the street).
       c. **Bounced light from probes baked once** for the still lamps (M-L), read by the guards too: done
          (`Scene/BounceLight.h`): traced when the scene starts, no baked files; a lamp put out takes its light with it.
          0.1 ms of GPU in the tavern, where its 18 lamps leave little difference to see; rooms of few lamps show it.
       d. **Every torch's shadow on High** (S-M): done (`PointLight.HighShadows`: tavern about +2 ms, street +0.7 ms on
          High). Shadow maps got cheaper at every level on the way (half the tavern's draws, 2 ms off Medium's frame).
          A finer volumetric fog (S): tried, not done: it shows in none of six scenes and costs 1.4 ms.
       e. Set aside until after the vertical slice (the owner, 2026-12-22). The depth pass, what culling saves for
          certain, is only 0.2-0.4 ms of the GPU in the street, the tavern, the stress test and the blockout (M1 Pro);
          what hidden lamps would save was not measured. Before the city map: occlusion culling (M-L: houses hide
          houses) and reflections for the wet streets' puddles, screen-space (M-L) or probes baked once (M).
   The rules every scene follows meanwhile: [`art/SceneStandards.md`](art/SceneStandards.md).
1. **The asset library** (the owner, 2026-11-27: before the places): materials batch 2 (done), the prop pipeline (3 below),
   the characters (4 below), AudioGen A and B (7 below), each into its catalog.
2. **The engine for a big map** (about 6 PRs, M-L in all; the plan approved by the owner on 2026-12-10), starting with
   the stress-test district: instancing, light culling, LOD and draw distance, room-bounded lights, alpha-tested
   materials, texture compression, collision proxies. **The stress test**: done (#88). `Scenes/Stress.pscene`
   (5,290 meshes, PropGen's props among them, 182 lights), `PenumbraRuntime --perf-out`, `Tools/Playtest/benchmark.py`
   (`compare` gives every following PR its before/after table) and the baseline on the M1 Pro in
   `research/StressTest.md`: 17.0 ms a frame, GPU-bound, 11,600 draws, up to 139 lamps in view left out. Next: light
   culling, then instancing; the Windows baseline is the owner's to run. **The lamps' still shadow layers**: done (#89),
   in place of light culling after the GPU's timers by pass showed where the time goes (shadows 6 ms, the light
   loop little): a lamp's map keeps its still casters and draws only the movers over a copy (`ShadowRefresh`,
   `ShadowMotion` in `Renderer/ShadowSlots.h`); shadows 7.2 -> 3.9 ms, the frame 17.6 -> 15.4 ms on the M1 Pro. The
   stress test's props stand on furniture now. **Instancing**: done (#90): copies of one mesh part with one set
   of textures are one draw call in every pass (the instance buffer holds each copy's matrix and material); draws
   9,250 -> 1,425, the CPU's render 8.3 -> 5.9 ms on the M1 Pro, the GPU about the same. **Room-bounded lights (A4,
   its lamps half)**: done (#91): the `Room` component (`Scene/RoomUtils.h`); a lamp in a room lights only inside
   it, on screen and for the guards, and one without a shadow map lights its room unshadowed instead of being left out
   (lamps left out on the route 139 -> 72; the demo levels' floor plans make the rooms). A surface turned away from a
   lamp no longer samples its shadow map. Cost: the frame 15.1 -> 16.3 ms (median), 17.8 -> 25.1 ms (95%: the
   manor's candlelit rooms, up to 70 lights a pixel loops over). Fewer shadow samples far away was tried and dropped
   (it cost more than it saved). The other half of A4 (interiors dim the sky's ambient light) is still to do. **Light
   culling (A2)**: done (#92): the view is cut into clusters (64-pixel tiles by 24 depth slices,
   `Renderer/LightClusters.h`), the CPU lists the lamps reaching each (their rooms included), and a pixel or a fog froxel
   loops over its cluster's lamps only. The frame 15.8 -> 12.3 ms (median), 21.2 -> 15.8 ms (95%), the GPU's
   lighting 5.5 -> 3.4 ms on the M1 Pro; the picture unchanged. **Interiors dim the sky's light (A4's other half)**: done (#93): `Room`'s
   `SkyLight` (default 0.3) is the share of the sky's ambient light inside its box, on screen (the light clusters list
   the rooms too) and for the guards alike. The first mission's playtest is unchanged (the guards' ambient light is
   small at night); on screen the interiors are darker (the sky map lit them warmly). **LOD and draw distance (A3)**:
   done in this PR: a model small on screen is drawn from PropGen's lighter files (`_lod1`, `_lod2`), and not at all
   under 0.4% of the screen's height (`Renderer/LevelOfDetail.h`; no table of size classes: the share of the screen
   sorts a cup from a bed). The triangles 498,000 -> 284,000, the frame 12.1 -> 11.5 ms (median), 15.0 -> 14.6 ms (95%)
   on the M1 Pro; the picture unchanged to the eye. **Alpha-tested materials (A5)**, in two PRs (the owner's choice):
   the picture, done in this PR: `Material`'s `AlphaCutoff` and `DoubleSided` (glTF `MASK`, `doubleSided`) cut holes
   where the albedo's alpha is low, in the prepass, the lighting, the shadows and the fog of war's eye map; a
   double-sided material without a cutoff (the characters') culls no face and cuts nothing. The stress test is unchanged
   (frame 11.6 -> 11.8 ms, within the runs' noise; graphics memory +23 MB, the shadow casters' larger records) (#95). The
   guards' rule for leaves (the owner chose density): done in this PR: `RigidBody.SightDensity` below 1 makes a body
   foliage; a silhouette point seen through a clump counts (1 - density) per clump, so a thick hedge nearly hides the
   thief and a single vine barely; lamps light through leaves by the same share; a walk-through bush is a trigger with a
   density; sound and the player's fog of war pass leaves (`docs/Perception.md`, "Foliage") (#96). No level has leaves
   yet: the playtests of the four levels are identical before and after; the vineyard and the plants bring them.
   **Texture compression (A6)**: done in this PR: textures are drawn in BC7 (colour sRGB, data linear) and normal maps in
   BC5, compressed once with their mips on every core (bc7enc_rdo, the owner's choice of encoder) and kept in the
   project's `.cache/Textures`, which exported games take with them (`docs/Rendering.md`). The stress test's graphics
   memory 831 -> 629 MB, the frame unchanged (11.9 -> 11.6 ms); the first load compresses 34 textures in about 3 s
   (#97). **Collision proxies (A7)**: done in this PR, engine support only (the owner's choice, 2026-12-14: no demo
   content uses MeshCollider, PropGen's props collide with boxes, the game update is 1.2 ms): a glTF's nodes named
   `<name>_col` are a MeshCollider's convex pieces instead of the drawn triangles, never drawn, fit for dynamic bodies
   too; ready for Blender's and Pixal3D's hero props. The engine plan for the big map is done.
3. **The prop pipeline** (M): Blender (installed then, with the owner's approval), `Tools/PropGen`, its skill, a prop
   lab, the architecture kit; Blender MCP beside the scripts decided then.
4. **The characters** (Quaternius: part 1 done, part 2 in progress), then **Pixal3D PoC** (M, hero props). **Kimodo PoC** (M) after the
   characters: Kimodo retargets onto our skeleton, so the skeleton is settled first.
5. **The mission's places**, one PR each (M): street and tavern; church and catacombs; vineyard; the manor's ground
   floor; its first floor. Materials batch 2 and emissive windows come with them.
6. **The mission's gameplay**: the leftovers cart (M), readables, keys, the tunnel, checkpoints (S-M), townsfolk.
   **Readables**: done (#87). `Scripts/World/Readable.lua`: F holds a note up (the paper picture with the game's
   own text, wrapped by `Scripts/World/Paper.lua`, which the picture lab shares), the thief stands but the world goes
   on, the mission's HUD steps aside; F or Esc puts it down. `add_readable` in `BuildDemoProject.py`; Manuel's note on
   the kitchen wall of `Mission1` (test in `MissionOneTests`, drive `Drives/ManuelsNote.jsonl`). Next for readables:
   books and the mayor's letter with the places, several pages when a text needs them.
7. **AudioGen** (M, local AI tools below), with Whisper for subtitles: package A's brief is approved
   (`research/AudioGenBrief.md`); it starts once the mission's world stands. Then B (music) and C (voices).
8. **Polish**: playtester series, the frame budget
   checked on Windows. **Agent playtester, package B: maps from above** (S-M: the runs drawn on a top-down picture
   of the level, engine screenshots of the key moments) comes here, or earlier if the blockout's playtests need it.

After the first mission: the rest of the art pipeline (the full-screen map and its picture, concept art, img2img
variations, the other AssetGen add-ons); **F2 / F3** drifting and reacting mist; movement and UI (below): rope
arrows, climbing, swimming, the scouting orb, map and compass, inventory.

The player character's jitter (Known bugs) waits for the owner to narrow it down.

**Later, discussed**: a full-screen map on a key (S as a static picture, M drawn from the level; the picture can
come from AssetGen, see below).

### The crypt's look everywhere: the order (approved by the owner, 2026-12-27)

From an analysis of every place in the slice against the crypt (no change to the game in it). One PR each, each with its
own short description and the owner's word before it starts; after each place the pictures before and after, the frame
rate, the hiding places (the light gem on a grid) and the playtester's 20 seeds a route.

1. **Two repairs** (S): the gaps beside the street's ground-floor windows; cover by the garden door and a careful way out
   for the bot (`research/VerticalSlice.md`, "Cover by the garden door"). Done.
2. **Package 6a** (M): the library, the first floor's corridor, the ledger and the story's end
   (`research/VerticalSlice.md`, "Package 6a"). Done.
3. **Package 6b** (S-M): the mayor's bedroom and the first floor's other rooms (`research/VerticalSlice.md`, "Package 6b").
   Done. The manor's limit is 2100 draws (the owner, 2026-12-27; 1700 before): it is a guard against a scene that grows
   unnoticed, not the engine's; the time limits stay.
4. **The tavern** (S-M; done: `art/SceneStandards.md` has what it taught, `research/TavernBrief.md` "Package 4" what
   changed), then **the street** (M; done: `research/StreetBrief.md` "Package 4").
5. **The manor's ground floor** (M; the riskiest for hiding; done: `research/VerticalSlice.md`, "The ground floor again"),
   **the garden and the yard** (S-M; done: the same, "The garden and the yard again"), then **the rest of the catacombs** (M; Medium is nearly full there). The dark passages
   stay dark for now.
6. **Flint and steel, and guards who notice a glow** ("Later: the thief's own light" below): before the sound, because it
   changes how the thief hides.
7. **Package 7**, sound and music, then **package 8**, the polish.

Beside the order (the owner, 2026-12-29): the light gem has the look of the duel's gauge (`feature/pvp-network`), a glass box in a
brass frame whose coil glows; what it measures has not changed.

Open: the light gem tells how lit the thief is, not whether he stands dark against something lighter (by the garden door
it shows 0 where a guard may make him out); a gem that warns of that too would be S-M and changes the rules, so it is the
owner's decision. Blender 5.2 LTS beside 4.5 LTS (supported until July 2027): a trial of its own after package 6, nothing
installed without the owner's word.

### Discussed: what the engine review found (2026-12-23)

The review ([`research/EngineReview.md`](research/EngineReview.md), measured at #129) is the evidence; this is what it
asks of the roadmap, put here at the owner's request (2026-12-24). **The places are proposals**: nothing below starts
without the owner's approval, and the vertical slice stays first. Problem numbers are the review's.

What it settled: the engine builds clean, passes its tests, holds 60 frames on Medium on the M1 Pro and is not being
rewritten over and over; guards cost next to nothing; a new effect is still cheap. The picture is held back more by content
than by the engine, and none of the slice's remaining packages needs a large engine feature. So the slice goes on, and
the engine gets only what is listed here.

| Finding | What to do | Size | Proposed place |
|---|---|---|---|
| **The RTX 3060 was never measured** (1); High's budget is worked out from data sheets | The owner has no such machine (2026-12-24): High stays an estimate and Medium on the M1 Pro is the budget that counts. Measure once a PC of that class can be borrowed or a tester has one, `--perf-out` files kept | S; what it shows may cost M-L | When a machine turns up, at the latest before a release |
| **CI took over two hours** (5); the drives drawn in software were 80-94% of the Windows test time (#131). The repository stays public (the owner, 2026-12-24): private, a month like the last would cost about 500 dollars | Done: the drives run once on Windows, in three jobs side by side; the owner's Mac stands in when GitHub has none (`AGENTS.md`) | S | Done, before package 5 |
| **Bounce light is on only in the tavern** | On in the whole manor, with a playtest before and after | S per room | Done: packages 5, 6a, 6b |
| **The fog of war paints black patches over lit fog** (9) | Done: the surface darkens, the haze in front of it stays lit (`docs/FogOfWar.md`) | S | Done, package 5 |
| **Torch shadows are equally soft at any distance** | Softness from the distance to what casts them, as the moon's | S-M | Package 6 |
| **Guards' cost is missing from `--perf-out`** (10) | Done: `systems_ms` (`docs/DebugTools.md`) | S | Done, package 5 |
| **Guards and the screen see different sky light** (2): 14 times on a floor, 37-104 on walls | One source for both, a test that compares them, new playtests of every level | S-M, then M | Before package 8's playtester series |
| **Loading freezes the picture for about a second** (4) | A loading screen at the three doors first; loading ahead on a thread later | S-M, then M | Package 8 |
| **Nothing is unloaded between scenes** (3) | Free what the next scene does not use | S-M | Package 8, at the latest before the full first mission |
| **Nine crossbow sounds are not for commercial use** | Replace or license them | S | Package 7 |
| **Nobody would notice an uglier picture** (8) | A few reference images compared in the tests | S-M | After the slice |
| **The renderer has no passes** (7) | Split `SceneRenderer.cpp` into passes, the picture unchanged; no render graph | M | After the slice, before the next full-screen effect |
| **One thread for everything** (6) | Decide once a Windows PC has been measured | L | After the slice |
| **Reflections, sparks and rain, eye adaptation are missing** | Reflections are item 17e above; the others need briefs | M-L each | After the slice |
| **The road to Steam is mostly unbuilt**: gamepad, settings, full screen, pause, saving, translation, notices, signing | A package list of its own (the review's section 8) | L in all | After the slice |

### Discussed: 2D art beyond tiling materials (the owner, 2026-12-06)

**The owner chose AssetGen 2D next** (2026-12-07), in this order: `ui.image`, the mission's first pictures from
ArtStudio, icons with background removal, material variations and emissive textures with the places.

AssetGen today makes only tileable PBR materials. What the mission also needs, none of it in the engine or the tools
yet:

* **Pictures in the UI**: done (#84). `ui.image(path, x, y, w?, h?, color?, uv?)` and `ui.image_size(path)`
  draw any texture asset on the pixel HUD (both backends, the bytes as authored), in one layer with `ui.rect` in the
  script's order, text above; the picture lab (`Scenes/PictureLab.pscene`, drive `Drives/PictureLab.jsonl`) shows a
  gallery, a menu over a picture, an inventory row and a note, on material previews until ArtStudio's finals exist.
* **Non-tiling pictures**: the first six done in this PR (`DemoProject/Assets/Textures/Pictures`, each with its
  `.json` provenance), chosen by the owner from ArtStudio's candidates on 2026-12-08: the mayor's portrait, the manor
  and its vineyard, a feast still life (the manor's walls), the tavern's sign (a boar with a tankard, no lettering:
  the models fail at it), the paper of Manuel's note (blank: the game writes the text) and the loading screen (a night
  street toward the manor). The sign and the paper are cropped to the board and the sheet. The picture lab shows
  them, and its note view Manuel's note on the paper (#85). Faces came out clean; lettering was avoided.
  **Pictures on walls**: done (#86). PropGen's `frame` family (portrait and landscape in polished ebony with a
  brass lip, a smaller oak one), `add_picture` in `BuildDemoProject.py` hangs a frame on a wall with the picture as a
  canvas in its opening (no engine change: the canvas's material wears the picture); the prop lab's bedchamber shows
  the portrait, the still life and the vineyard. The levels hang them when the places are built.
* The items already under "art pipeline" below: the full-screen map's picture, concept art of places, img2img
  variations (wet, mossy, dirty), emissive textures (lit windows), inventory icons with background removal
  (BiRefNet), better height maps, upscaling.

Proposed as one package, **AssetGen 2D** (M, about 2-3 PRs): 1. `ui.image` (the non-tiling pictures themselves
come from ArtStudio, below); 2. inventory icons with background removal (a new model: the owner's
approval before the download); 3. img2img variations and emissive textures, when the places are built.

**ArtStudio, the image studio** (the owner, 2026-12-06; done in this PR, `Tools/ArtStudio/README.md`): a local
page started by `Tools/ArtStudio/start.command`, in which the owner makes pictures himself and agents make them from
the command line (`penumbra-generate-picture`), into one gallery outside git (`~/AI/pracownia`). A Polish description
is translated online to an editable English prompt; kinds with the world's style and size (a painting, a portrait, a
tapestry, a sign, paper, concept art, a loading screen, an icon, free); series of up to 8 variants; favourites,
"to fix later" and rejected (never deleted); edits of a chosen picture that change only what is asked (FLUX.2 klein's
edit mode) and similar variants (Z-Image image to image), every version kept as a tree; a picture saved as final into
`DemoProject/Assets/Textures/Pictures/` with its provenance (every step's model, revision, licence, prompts, seed).
On the models already on the Mac (Z-Image Turbo, FLUX.2 klein 4B, both Apache-2.0), offline, one at a time. Later,
each with the owner's approval: masks, upscaling (SeedVR2), background removal for icons (BiRefNet), final pictures in
the asset library.

### Discussed: a grimier town, the missing materials, stained glass (the owner, 2026-12-14)

Added at the owner's request; each package still gets its brief and estimate approved before it starts.

* **The missing materials** (S-M, AssetGen on the Mac, the owner chooses in the texture catalog). The game has 28
  tiling materials, mostly clean: stone, plaster, planks, tiles, cobbles. To build the mission's places it still lacks
  mud and muddy cobbles (the street's gutters), straw and rushes (stable, tavern floor), soot-blackened and damp,
  mouldy plaster, rotten and weathered planks, mossy stone, wattle and daub, sacking and dirty cloth, a midden's refuse,
  and stained, greasy tabletop wood. **Approved** (2026-12-15) as materials batch 3, with river stones for the village:
  [`research/MaterialsBatch3Brief.md`](research/MaterialsBatch3Brief.md). **Done**: 48 variants generated, 26 in the game
  (all that tile and look right: the owner wants several per purpose), on two new rows of the mood lab's sample wall;
  rushes on boards, bare wattle, linen, canvas and a reedy bank would not tile and are left to props and decals. Some come cheaper as variations of the chosen ones (wet, mossy, dirty: the
  img2img item below).
* **A grimier, more medieval look** (M-L in all; engine and content). Today a street is one clean material per surface,
  evenly worn. Proposed, in order of what it buys:
  1. Dressing (S each place, content only): refuse, straw, rags, broken barrels, puddles of filth in gutters,
     washing across the lanes, cobwebs and hanging herbs (alpha-tested since #95), soot above every hearth and torch.
  2. Decals (M, engine, both backends): pictures projected onto walls and floors (stains, soot, damp, cracks, mud
     splashes at a wall's foot), with alpha and normal; the biggest change for the money. Not in the engine yet.
  3. Two-material blending (M, engine): a second material painted in where a mask (or height above the floor)
     says, e.g. mud creeping up a wall's base, moss in the cobbles' joints. Not in the engine yet.
  4. Wet surfaces (S-M, engine): darker, glossier ground and puddles while it rains (the storm exists; its surfaces
     stay dry today).
  5. Light and air (S, content): warmer, dimmer lamps, smoke from chimneys (smoke volumes exist), the fog's colour.
* **Stained glass** (the owner wants a window and a ceiling of coloured glass lighting a room from outside, and
  guards seeing the thief through it). What the engine does today and what it would take:
  * **The picture** (S): the glass's design from ArtStudio (the picture pipeline exists), with lead lines; one
    concept first, for the owner to choose.
  * **The pane on screen** (S, works today): a translucent, double-sided material (`Material.Translucent`) with the
    picture as albedo, glowing a little when lit from behind (`Emissive`).
  * **Guards seeing through it** (S, works today): the pane's body gets a `RigidBody.SightDensity` (#96), e.g. 0.4
    for thick coloured glass: a guard sees the thief through it at 60% of what he would see in the open, lit as he is
    on his side; `TransparentToSight` lets him see as through clear air. The player's fog of war already passes it.
    Not modelled: the glass's colour tinting the thief (perception judges brightness only).
  * **Coloured light in the room** (M, engine, both backends, the hard part): translucent surfaces cast no shadow
    today, so the sun passes a window uncoloured where the wall's hole lets it through. Two ways:
    * A light *cookie* (M): a spot light (or the sun) projects the window's picture, so the floor gets the
      coloured pattern; the volumetric fog shows the coloured shafts. Perception would sample the cookie's
      brightness where the thief stands (needed: guards must agree with what is drawn).
    * Coloured shadow maps (L): translucent casters write their colour into the lamps' and the sun's shadow maps,
      for any light through any glass. Exact, but a larger change to every shadow pass.
    The cookie first: it covers a window and a skylight with a light placed behind each.
  * **How the light must look** (the owner, 2026-12-15, on the chosen concept `concept_chapel_stained_glass`: the
    patch on the floor does not match the glass's colours). Coloured glass is a filter: each pane passes the light of
    its own colour, so what reaches the floor is the sun times the pane's colour times the floor's colour. The floor
    therefore must change colour, piece by piece:
    * the patch is the window's picture, stretched along the floor by the sun's angle and softened at its edges (the
      sun is not a point: about 1 cm of blur per metre between window and floor), so far from the window the lead
      lines blur and the colours run together;
    * blue panes pass much less light than amber or clear ones, and a warm brown floor absorbs blue: blue pieces
      come out dark, greyish violet, red and amber bright. That is why a red-orange patch is half right; the blues
      must still be there, darker;
    * the shafts in the dusty air carry the same colours (the air scatters what passes it), not white.
    For the engine: the cookie is the glass picture itself (its colours as the light's filter, its alpha the lead);
    the light's colour times the cookie lights the floor, and the volumetric fog must sample the same cookie for the
    shafts. Perception reads the brightness of the tinted light (blue patches are darker places to hide).

### Later: the thief's own light, a flint and steel (the owner, 2026-12-25)

From his walk through the catacombs: he lost his way in a dark passage and had to turn back to a lamp to see where he was
going. He finds that realistic, so the passages stay dark for now; the thief gets a short light of his own instead, which
gives him away while it lasts. The idea is approved (2026-12-25); its brief comes first. After the crypt's picture, a PR for each part.

1. **Flint and steel** (S-M): a key strikes a spark that lights a few metres for a second or two, with a quiet click guards can
   hear (Noises). The guards see it by the light they already share with the picture. It needs a light in his hand (as the
   watchman's lantern hangs from its bone), a hand clip, a sound and a pause between strikes. Tests: the light gem rises and
   falls with it, a guard in view notices, one behind a wall does not.
2. **Guards notice a glow round the corner** (M; decided with part 1, which is too safe without it): today a lit thief is seen,
   but probably not a wall lighting up while he himself is out of sight (to be checked first). A calm guard
   comes to look; he must not chase the lamps and the watchmen's lanterns that belong there.

* **Risks**: more light means more ways to be seen, so the playtester's series before and after on every level; the guards' new
  sense must not raise false alarms; one more shadowed light where Medium is nearly full (the crypt, 11.1 of 12 ms).
* **Discussed, not chosen**: a candle end that burns until put out, one hand taken (no crossbow, no blackjack) (M). A player
  might simply walk with it all the time, and the dark would stop mattering.

### Later, discussed: fog for interiors, cellars and horror

Each package needs the owner's approval before its brief. All three change `FogMedium::DensityAt` and the shaders
together, so guards see what the player sees without touching perception.

* **F1 Fog-free interiors**: done (above).
* **F2 Drifting ground mist** (S-M): 3D noise and wind in the density (Environment/FogVolume: scale, strength,
  speed), deterministic from game time, the same on CPU and GPU; about +0.1-0.2 ms.
* **F3 Mist that reacts** (M): the thief's and NPCs' steps part the mist and leave a fading trail, an opened door
  gives a gust; a bounded number of disturbances in `FogMedium` (guards see the same); about +0.05-0.15 ms; soft
  motion (froxel resolution, temporal smoothing).
* F2 and F3 are research first (the owner, 2026-11-25): whether mechanics or animation make the fog more than static.
  The Stealth cellar's smudge on the wall goes with them; until then the fog stays as it is.
* Rejected: a full fluid simulation (L+, beyond the frame budget).

### Later, discussed: art pipeline (AssetGen)

Each item needs the owner's approval before its brief. Generation runs on the Mac (`Tools/AssetGen`); results keep
their provenance and go to the texture catalog; materials follow `docs/art/World.md`.

* **More materials** (S per material): brick, fired clay roof tiles and brass (both fail the seam test so far).
  The first mission's set is done (above).
* **The full-screen map's picture** (S): one generated image for the map item above.
* **Concept art of locations** before their levels are built (S).
* **Material variations through img2img** (S): wet, mossy and dirty versions of a material, against the repetition
  of one tile. Needs mflux's image-to-image path with the pinned model.
* **Emissive textures** (S), e.g. lit windows; `Material.EmissiveTexture` already exists.
* **Better height maps** (S): normal maps from depth instead of the albedo's brightness, with Depth Anything V2 Small
  (Apache-2.0; it replaces DepthPro here), one of the AssetGen add-ons under "Local AI tools" below.
* **Inventory icons with background removal** (S-M): background removal with BiRefNet (MIT), one of the AssetGen
  add-ons under "Local AI tools" below.
* **A decal system in the engine** (M-L): stains, cracks, moss laid on any surface. Renderer (a decal pass or
  deferred decals in the forward renderer), Scene (a component), editor placement.
* Rejected for now: generating character textures on their unwrapped UVs (L, poor quality).

### Later, discussed: local AI tools

Each package needs the owner's approval before its brief. The tools, their licences and the house rules (one model
at a time, weights in `~/AI/huggingface`, uv per tool, pinned versions, provenance beside every result, approval
before any install) are in [`research/AITools.md`](research/AITools.md).

* **Agent playtester**: package A done (docs/Playtest.md); package B in "Next" above.
* **AudioGen** (M): a tool on the AssetGen model. Package A (effects, ambience, a listening room) with Stable Audio
  3 Small SFX, brief approved (`research/AudioGenBrief.md`); B music (ACE-Step 1.5 against Stable Audio 3 Small
  Music); C voices (Chatterbox Multilingual + Whisper).
* **Kimodo PoC** (M): text to animation, retargeted in Blender onto our skeleton; whether it fits in 16 GB.
* **Pixal3D PoC** (M): photo to a 3D prop with PBR textures, cleaned in Blender.
* **AssetGen add-ons** (S each): Depth Anything V2 Small (height maps: the "better height maps" item above),
  BiRefNet (background removal: for the inventory icons above), Real-ESRGAN (upscaling); Whisper for subtitles.

### Later: movement and UI (~12+ sessions)

Rope arrows (#9), climbing and mantling (#26), swimming (#27), scouting orb (#28), map,
compass and readables (#30), inventory and shop (#29).
