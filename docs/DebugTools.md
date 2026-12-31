# Runtime testing tools

`PenumbraRuntime` carries a set of tools for playtesting and tuning, drawn with Dear ImGui over the game.
Development builds (debug, release) always have them; a shipping (Dist) build only with `--dev`. They need a
window (nothing is drawn headless).

| Key | Tool |
|---|---|
| F3 | performance overlay |
| F4 | debug panel and the inspector (frees the mouse; the game gets no input while it is up) |
| F5 | freelook: the camera leaves the thief |
| F6 | pause / resume the simulation |
| F7 | fog of war on / off (what the thief sees, or the whole level) |

`--debug-ui performance,panel,freelook` opens any of them at start; `notarget` ticks the panel's "Guards ignore the
thief" from the start; `noshadowcache` draws the lamps' shadow maps the earlier way, whole at any change in their
reach (to measure the still shadow layers against); `noinstancing` draws every copy of a mesh with its own call (to
measure instancing against); `nolightculling` has every pixel loop over every light (to measure light culling against); `nolod` draws every model at
full detail at any distance (to measure the levels of detail against); `nocompress` uploads textures as 8-bit RGBA (to
measure texture compression against, `docs/Rendering.md`); `noedgesmooth` leaves edges stair-stepped (to measure
edge smoothing against); `notaa` draws each frame alone, without the temporal anti-aliasing's jitter and history (to
measure it against); `nohighshadows` leaves out the shadows lamps cast from High up only (`HighShadows`); `scale50` to `scale100` sets the percent of the picture's size the 3D scene is drawn at before the
upscaling (`scale100`: none; `docs/Rendering.md`, "Upscaling"). F1 (the game's controls panel) and F12 (screenshot) stay with the game.

`--perf-out <file>` writes the performance tool's numbers twice a second as JSON lines (the game's clock, frame,
update, CPU render and GPU times, the GPU's time by pass (`gpu_passes`), draw calls, triangles, shadow views drawn and
shadow maps brought up to date by a copy (`shadow_copies`), culled objects, lamps left out, the most lamps one pixel
loops over (`cluster_lights_max`), memory, graphics memory, the
thief's position and the simulation's time by system (`systems_ms`: scripts, navigation, physics, perception and the rest,
so what the guards cost)); `Tools/Playtest/benchmark.py` reads them along a playtester route (docs/Playtest.md, "Benchmark").

## Size, sharpness and the user's settings

The tools draw with Roboto (UI, Apache License 2.0) and Cousine (numbers, F3, the editor's console; SIL Open Font
License 1.1), both shipped with Dear ImGui and compiled into the executables
and rasterized at the size and pixel density they are drawn at, so they are sharp on Retina and at any size. The
panel's size follows the window's height (1080 lines = 1, in window units, so Retina and display scaling change
sharpness, not size) times **UI size** (F4 → Camera and time, 0.5 to 2). **3D resolution** sets how many pixels the
3D picture has: *Automatic* is one per window unit (all of them on a normal screen, half on Retina, the frame
rate of a normal screen), or 50%, 75% or 100% of the window's pixels. `--render-scale 0.25-1` overrides it for
one run. **Picture quality** (Low, Medium, High, Ultra; `docs/Rendering.md`, "Quality levels") is kept with them and
switches at once; `--quality low|medium|high|ultra` sets it for one run, until it is changed in the panel.
Medium draws the scene at 75% of that resolution and brings it up (`docs/Rendering.md`, "Upscaling"); the HUD keeps all of it.

Both choices are shared with the editor (View → UI size, 3D resolution) and kept per user, outside projects, in
`Settings.json`, next to the panels' layouts (`EditorLayout.ini`, `RuntimeLayout.ini`): `%APPDATA%/Penumbra` on
Windows, `~/Library/Application Support/Penumbra` on macOS, `~/.config/Penumbra` elsewhere. `PENUMBRA_USER_DIR`
moves the folder (agents and tests use it so they never change the owner's settings). Headless runs never read or
write it.

The editor starts with a docked layout when it has none saved (the first start, or a new user folder): Hierarchy
with Content under it on the left, Properties on the right, the viewport in the middle with Console and
Statistics as tabs under it. Play, the gizmo modes and the frame time run along the top of the viewport (a click
on the frame time shows Statistics). Panels can be dragged to dock elsewhere, tabbed or torn off, and the
layout is remembered; **View → Reset layout** brings the default back.

The editor's panels:

* **Properties** shows each component's fields in the order the registry lists them, labels on the left, with their
  units in the values ("1.650 m"), groups for long components (Perception: Sight, Adaptation to light, Suspicion,
  Hearing, Reactions, Touch and close range) and coloured X/Y/Z for vectors. Hovering a label shows its key (the
  name scene files, Lua and the automation API use); right-click it to reset the field or copy its value.
  Right-click a component's header to reset it, copy or paste its values (JSON, so they also paste between the
  runtime's inspector and the editor) or remove it. The runtime's F4 inspector uses the same widgets.
* **Hierarchy**: a coloured letter says what each entity is (G guard, T thief, L light, C camera, E environment,
  S scripted, P prefab instance, A sound, B physics body, M mesh, - group; hover it for the word). Search filters
  by name at any depth. F2 or a double click renames. Right-click on empty space creates things, prefabs
  included.
* **Content**: right-click a file to open it, place a prefab, copy its path or show it in Finder/Explorer; a
  folder to create a Lua script in it.
* **Console**: Info / Warnings / Errors toggles and a text filter; right-click a line to copy it, empty space to
  copy everything shown.

`--window-screenshot <file.png>` with `--frames N` saves the window's last frame as it is shown, the tools and
the editor's panels included (`--screenshot` saves only the 3D picture). It works in the editor and the runtime,
in windowed runs.

## Where the tools open

The tools open clear of the game's HUD (objectives and controls on the left, compass and loot top right, the
noise probe bottom left) and of each other (`Debug/ToolsLayout.h`): F3 at the top centre, F4 down the right side
under the compass. F4 can be moved and resized, and keeps its place and size between runs (`RuntimeLayout.ini`
in the user's folder, see above).

## Performance overlay (F3)

At the top centre (under the freelook banner while it shows), refreshed twice a second over the frames since the last refresh:

* **FPS** and frame time (average, best, worst) with a graph of the last 240 frames; the blue line is 60 FPS.
* **CPU**: the process's CPU time over wall time, as a share of one core (100% = one core busy) and of every
  logical core; the time the simulation (`update`) and the CPU side of rendering (`render`) take per frame.
* **Systems**: what each step of `Scene::RunRuntimeFrame` costs (scripts, navigation, physics, contacts, stims,
  perception, smoke, audio, ragdolls, animation, fog of war, deferred destruction), averaged (`Scene::GetFrameProfile`).
* **GPU**: the time the GPU spends on a frame (timestamp queries around `SceneRenderer::Render`, read back a
  few frames later; "no timer" until the first arrives) and video memory: used of budget on D3D12 (DXGI) and on
  Vulkan with `VK_EXT_memory_budget` (MoltenVK has it); otherwise only the size of the GPU's memory.
* **RAM**: the process's resident memory (working set), its peak, and the machine's installed memory.
* Draw calls, triangles, lights, shadow views and culled objects of the last frame; entity and body counts; "left out" when lamps in view with
  `CastShadows` found no free shadow map and were left out of the picture (more than 8 point or 8 spot lamps reach it).

## Debug panel (F4)

The panel is a row of tabs: **Fog of war**, **Fog**, **Weather**, **Guards**, **Noise**, **Inspector** and **Time**
(camera, time scale, UI size, 3D resolution). Sliders leave their labels enough room never to be cut.

**Fog of war: what the thief sees** (`FogOfWar.md`): the switch (also F7; it lasts across scene loads and
overrides the level's FogOfWar component, without changing it), and the thief's FogOfWar settings live: whether
it is on for him and hides guards, the cone, its soft edge, the awareness circle, the view distance, and how
dark and grey the unseen part is. Values tuned here are not saved: copy them into the level. The count shows the
guards and bodies hidden right now.

**Weather: lightning and storms**: which directional light has the shadow map now (the brightest with
`CastShadows`; a flash takes it from the moon), and, in a level with a weather script (`WorldEvents.lua`),
"Lightning strike" (a flash now, thunder after it), "Start storm" / "End storm", and "Flash length", which holds
each flash up to 5 s to look at what it lights (0: the level's own, 0.15 s).

**Guards: sight and hearing** draws, for every awake NPC with `Perception`:

* the **view fan**: its whole field of view (130 degrees by default) at eye height, every ray cut where a wall,
  a closed door or a crate stops the eye (characters do not). Bright: the focus cone (90 degrees); dim: the side
  bands where the thief's contrast counts for half. Colour = state: green unaware, yellow suspicious, orange
  investigating / searching, red alarmed. Light is not in the fan: whether he makes the thief out depends on the
  contrast (the label).
* **magenta lines** to the thief's silhouette points this guard has a line of sight to (bright in focus, pale
  in the bands);
* **amber dots** on the places a light out of place (the thief's flint, `StrayLight`) lights up for him, with a line to where
  he would go to look; bright when he notices, pale when it is too faint;
* a **suspicion bar** over his head and a line to what he is reacting to;
* a **label**: state, reaction strength and time left with its cause, suspicion, and the thief as this guard
  sees him right now: stimulus `B` (>= 1 is seen), visible points, contrast against the threshold
  (`PerceptionSystem::ComputeVisibility`, docs/Perception.md).
* **noise rings** for every noise the game makes (footsteps, impacts, doors...; or only test noises): blue, how
  far it carries at all; orange, where it is still 4 loud (a guard walks over to look). Rings ignore walls; a
  test noise's report below does not.
* the navmesh with agents' paths, and colliders, on request.

**Guards ignore the thief** (`PerceptionSystem::SetIgnoreIntruders`): no sight, no touch, no hearing of noises
he makes (footsteps). Bodies, arrows and thrown objects still alarm them. It lasts across scene loads.

**Test noise**: with "left click in the world: makes the noise" (or with Shift held), a click on the level (through characters, onto the floor or
a wall) makes a noise of the chosen loudness there (`NoiseProbe::Emit`, cause `Debug`), heard like any other.
The panel lists every NPC who will hear it, at what level after distance, walls, doors, paths and ambient noise,
and the reaction that starts. The reference table (click a row to pick it) is the demo's sounds:

| L | example |
|---|---|
| 1 | sneaking on stone, a lock pin set, a moss arrow |
| 2 | a light switch, a key turning in a lock, the thief's flint struck |
| 3 | walking, a twig, a door creaking open, a blackjack, a bowstring |
| 4 | a door falling shut |
| 5 | running on stone, a knife dropped on stone |
| 6 | a pot banged on the stove |
| 7 | a table knocked over, running on a metal grate |
| 8 | a shout |
| 8.5 | the copper jug knocked off the table onto wood |
| 9 | a metal bucket on cobbles |
| 10 | the alarm bell, an explosion |

The log under it lists the last noises the game made with their loudness and cause.

**Camera and time**: freelook and its speed, pause (F6) and single steps, a time scale (0.1x - 4x) for watching
a patrol or a search in slow motion or fast forward.

**Fog and volumetric light** (folded; `Fog.md`): the level's fog live, not saved: volumetric on or off, density,
its own glow, height and height falloff, scattering and forward glare. Guards see through the fog the sliders set.

## Inspector (F4)

With the panel up, a **left click** on anything in the level selects it (pick "left click in the world: makes the
noise" in the panel, or hold Shift, to make test noises instead). A click on a part selects the whole: a guard,
not his helmet; a torch, not its flame. The selection gets a yellow box. Guards the fog of war hides cannot be
clicked (F7 shows them). Selecting something (or starting to place it) brings the **Inspector** tab forward; it
shows:

* its name, what kind of thing it is (NPC, thief, body, light, a scripted object named after its script such as
  Door, loose object, a prefab's name...) and the object it belongs to (click to go up);
* the components that matter for that kind first, open (a guard: Perception, Vitality, NavAgent, Script...; a
  lamp: its light and flame; a door: its script's properties), every other component folded below, and its
  parts (children) to select. Every field is editable and applies at once; runtime state (suspicion, alert
  level...) is shown read-only under each component.

Edits are **not saved**: "Copy values" puts the object's components on the clipboard as JSON (the scene file's
form) to carry good values into the level or `Tools/BuildDemoProject.py`. Some fields are read only when a system
starts (a collider's shape, a body's mass, a navigation agent's radius): changing them does nothing until the
level is loaded again.

A **right click** on an object (a click, not a freelook drag) selects it and opens its menu; the same actions sit
as buttons at the top of the inspector:

* a guard or servant: **Knock out**, **Kill**, **Calm down** (ends his reaction), **Ignores the thief** (this one
  NPC neither sees, touches nor hears him; `PerceptionSystem::SetIgnoresIntruders`), **Only his view cone** (the
  other fans are hidden);
* anything with lights on it or below it: **Light off / on** (the lights' `Enabled`, which guards see too);
* everything: **Move here...** (then left-click where it goes; Esc cancels: a character is teleported, a limp
  body moves whole), **Copy values**, **Delete**.

## Freelook (F5)

The camera detaches from the thief and starts where the game camera was. Hold the right mouse button to look,
WASD to move, Q/E down/up, Shift for four times the speed, the wheel to change the speed. The game goes on (pause
with F6); the thief does not move. The guards' overlays are drawn while it is on, so their fans and labels can be
followed from above. F5 again returns to the thief's camera. The fog of war stays the thief's: from freelook you see
what he sees (and what he does not, dark); F7 shows the whole level.

## For engine code

The pieces are engine code with tests (`PenumbraTests/src/DebugToolsTests.cpp`, suite `Debug`):
`Debug/PerformanceMonitor`, `Debug/FreeCamera` (with `ScreenRayDirection` / `WorldToScreen`), `Debug/NoiseProbe`,
`Debug/ObjectInspector` (picking, the kind of object and its key components, the menu's actions;
`InspectorTests.cpp`), `ImGui/ComponentInspector` (the field widgets, shared with the editor's Properties panel),
`Debug/DebugOverlays` (shared with the editor's "Perception debug" view), `Debug/ToolsLayout` (where F3 and F4
open), `Platform::GetProcessUsage`,
`RenderDevice::QueryVideoMemory`, `SceneRenderer::GetGpuTimeMs`, `Input::SetGameInputBlocked`. The ImGui panel is
`PenumbraRuntime/src/RuntimeDebugPanel`.
