# Engine review: the state of Penumbra

Status: **for the owner to discuss** (2026-12-23). An audit of the code and of measurements at commit `9b18581`
(#129). Checkpoints (#130) were merged while this was written: they are in no measurement or count below. It compares
nothing with other engines and recommends neither staying nor leaving. Ideas in it are "to discuss";
`docs/Roadmap.md`, "Discussed: what the engine review found", lists them with a proposed place for each.

Every claim is marked:

* **[M]** measured for this review (the command is in "How it was measured");
* **[C]** read in the code or the repository, with the file and line;
* **[J]** a judgement: an opinion resting on the other two.

Sizes: S is up to a day of an agent's work, M a few days, L a week or more (the roadmap's own scale, so [J] everywhere).

## Summary

**What is solid**

* It builds and passes. Debug and release compile from scratch in 52 s and 72 s with no compiler warnings, and all 46
  CTest entries (380 test cases among them) pass in both. [M]
* It holds the frame rate the owner set for this Mac. Medium at 1600 x 900: the tavern 13.8-14.8 ms a frame, the street
  9.0-10.0 ms, the mission's route 9.1 ms (60 fps is 16.7 ms). [M]
* Guards are cheap: 14 of them cost 0.03-0.14 ms a frame on average, 0.8% of a frame at worst. [M]
* It is not rewritten over and over: 66% of today's engine and shader lines date from the first week. [M]
* A new effect is still cheap to add. The last twelve picture effects added a median of 34 lines to `SceneRenderer.cpp`
  and 145 to the engine. [M]

**What is weak**

* **The target machine has never been measured.** High is meant for an RTX 3060 on Direct3D 12; every number the
  project has comes from one Mac through MoltenVK, and CI draws Windows in software. [C]
* **The screen and the guards disagree about the night sky.** In the mission a floor gets 14 times more sky
  light on screen than the guards assume, walls 37 to 104 times. It matters where no lamp reaches, which is where a thief
  stands. How much it changes being seen was not measured. [M]
* **Nothing is unloaded between scenes.** The manor takes 336 MB more RAM and 165 MB more graphics memory when reached
  through the tavern and the street than on its own. [M]
* **Everything loads and runs on one thread**: about a second of a frozen picture at a scene change, and a 13 ms
  stall when perception is the first to need a texture. [M]
* **CI became ten times slower in six weeks**: 12 to 127 minutes (weekly medians). [M]

**What the picture is limited by.** In the tavern and the street more by content (models, texture scale, faces, few
lamps) than by the engine; in the manor entirely by content: it is grey boxes. The engine's own limits that show
today: no local reflections, no particles, a fixed exposure, torch shadows equally soft at any distance, and the fog
of war's black patches. [J]

**Was it Sisyphean work?** 130 changes in 45 days: 52 to the engine, 29 to assets, 28 to the game, 18 to tools, 3 to
documents. There is little repeated repair, but the weeks lean towards the engine and the assets: since
2026-11-16 the game itself got 16 of 106. Of the slice's five remaining packages none needs a large engine feature. [M] / [J]

**What would survive a change of engine.** Models, textures, sounds, the Python tools and the design survive nearly
whole. The perception formulas survive; what feeds them light does not. Scenes need a converter, the 6,800 lines of
Lua a new API underneath or a rewrite, and the renderer, the editor and the automation stay behind. [J]

**The road to Steam** is mostly unbuilt: no gamepad, no settings screen, no full screen, no saved game, no
translation, no installer, signing or Steamworks. Consoles need a new graphics and platform layer. [C]

## How it was measured

MacBook Pro, M1 Pro, 16 GB, macOS 27.3 (26C62), AppleClang through the repository's presets, Vulkan on MoltenVK. Memory free
before: 82-86% (`memory_pressure`). Release, windowed, 1600 x 900, 3D picture at 1600 x 900 (75% of each side on
Medium), no vsync. A separate worktree of `9b18581`; no file of the engine, shaders, scripts, scenes or tests changed.

Conditions that were not ideal: the Mac ran **on battery** (91% falling to 73%, low power mode off, no thermal warning),
and Safari and the Claude app were open. The two series of drives differ by up to 1.4 ms, so differences smaller than about
1.5 ms mean nothing here.

| What | Command |
|---|---|
| Build | `cmake --preset macos-debug`, `cmake --build --preset macos-debug`, the same for `macos-release` (what `Tools/Build.sh` runs) |
| Tests | `Tools/Test.sh debug -j 4` and `Tools/Test.sh release -j 4`, side by side |
| Drives | `PenumbraRuntime --project DemoProject --scene Scenes/<S>.pscene --drive DemoProject/Drives/<D>.jsonl --quality medium` or `high` `--width 1600 --height 900 --no-vsync --perf-out <file>` |
| Benchmark | `python Tools/Playtest/benchmark.py --scene Scenes/Mission1.pscene --route Playtest/Mission1/BackLanes --width 1600 --height 900`; `Stress.pscene` with `--notarget` |
| Loading | `PenumbraRuntime --scene <S> --quality medium --frames 1 ...`, the whole process timed, three times |
| Peak RAM | `/usr/bin/time -l` round the runs above |
| Perception | a small program outside the repository, linked with the release library (section 4), and `PenumbraTests -tc="Perception benchmark*" --no-skip` |

## 1. Baseline

| | Debug | Release |
|---|---|---|
| Configure from nothing | 452 s, nearly all of it downloading dependencies | 5 s (dependencies there) |
| Build from nothing | 52 s (412 steps) | 72 s |
| Compiler warnings | 0 | 0 |
| Tests | 46 of 46 passed, 277 s | 46 of 46 passed, 93 s |

[M] CMake itself prints two deprecation warnings from GLM's scripts. 380 doctest cases run and 5 are skipped on purpose
(two benchmarks, three reports). The tests of both builds ran at once, so alone each would be faster.

Release, one file touched, then built again [M]:

| Touched | Time |
|---|---|
| Nothing | 0.1 s |
| `StimSystem.cpp` | 2.8 s |
| `SceneRenderer.cpp` | 5.7 s |
| `ScriptBindings.cpp` (sol2's templates) | 18.1 s |
| `Lighting.hlsli` (every shader that includes it) | 1.0 s |
| `Components.h` | 49.4 s (82 steps, nearly the whole engine) |

One debug suite, `Unit.World`, takes 272 of the 277 seconds; the same suite takes 43 s in release.

**CI.** The macOS job needed several attempts for the newest pull request (#130) before all checks passed. That job often gets no runner
("The job was not acquired by Runner of type hosted"), so the audited commit has **no macOS result in CI**; this
review's local run stands in for it.

## 2. Architecture and code

### Modules

Penumbra is 30,000 lines of C++ in the engine, 2,600 of shaders, 3,700 in the editor and runtime, 16,400 of tests, 6,800
of Lua and 17,500 of Python. [M]

The map in `AGENTS.md` is right about what lives where, but leaves out three modules: `Math`, `Project` and `UI`. It
does not say that the modules form circles. From the `#include` lines [C]:

* **`Scene` is the hub.** `Scene/Scene.cpp:4-18` includes AI, animation, audio, navigation, physics, scripting, stims and
  UI, and each of those includes `Scene`. None of them can be taken out without the entity-component core.
* `Core` is not the bottom layer: `Core/Application.cpp:4` and `:7` include the asset importers and the render device.
* `Animation` and `Asset` include each other.
* **`AI` does not include `Renderer`.** The renderer includes one AI header, the fog of war (`SceneRenderer.cpp:4`).

| Can be taken out | What holds it |
|---|---|
| Easily: `PerceptionModel`, `LightUtils`, `FogUtils`, texture compression, light clusters | pure functions, plain data |
| With work: animation, stims, navigation, the physics and audio wrappers | `Scene`, `Entity`, `Components.h` |
| Not on its own: `Scene`, `Scripting`, `SceneRenderer`, `Automation` | they know nearly everything |

### The renderer

`SceneRenderer.cpp` has 2,990 lines, `Render()` 703 of them (lines 2155-2857). There is no notion of a pass: one
`struct Impl` holds every pipeline, texture and binding, and `Render()` also builds the HUD's geometry. A new effect
touches up to eight places: the shader, its list, handles, layouts, pipelines, targets, `Render()`, settings. [C]

**Does that slow effects down? Not measurably so far.** The function grew from 262 to 702 lines and 49 of 130 changes
touched the file, yet effects stayed small [M]:

| Effect | Engine lines added | In `SceneRenderer.cpp` |
|---|---|---|
| Volumetric fog (#26) | 749 | 158 |
| Room grime (#104) | 96 | 1 |
| Bounce light, even fill (#105) | 100 | 1 |
| Colour grading (#106) | 51 | 4 |
| Parallax (#108) | 59 | 1 |
| Decals (#109) | 406 | 74 |
| Edge smoothing (#110) | 65 | 13 |
| Wet surfaces (#113) | 75 | 4 |
| Contact shadows (#118) | 198 | 54 |
| Temporal anti-aliasing (#124) | 406 | 131 |
| Upscaling (#125) | 190 | 78 |
| Bounce light from probes (#126) | 764 | 83 |

Effects inside the lit shader are nearly free to add; those needing a pass and targets of their own cost 50-160 lines of
wiring. What is still missing (reflections, particles, eye adaptation) is of the second kind. The risk is less the
writing than breaking the order of passes, which no test names. [J]

* Splitting the file into pass classes with the same behaviour: **M**. The 58 renderer tests make it fairly safe.
* A render graph (passes declare what they read and write; targets and barriers follow): **L**. NVRHI already tracks
  resource states, so the gain is order, shared targets and memory rather than correctness. [J]

### Errors, ownership, threads, lifetime, loading

* **Errors**: the rule "errors are values" is kept. Script errors are caught and logged with the script and entity
  (`ScriptEngine.cpp:72`), bad scenes are refused with a message, and there is not one TODO or FIXME in the code. [C]
* **Ownership**: clean. Raw `new` appears only for Jolt's and NVRHI's counted objects; the exception is `Application`,
  which owns its layers through raw pointers. [C]
* **Threads**: the simulation and the drawing share one thread (`Core/Application.cpp`, `Run`). Others exist inside Jolt,
  during texture compression and the bounce light's tracing, and for the editor's command server. There is no job
  system. [C]
* **GPU resources**: reference counted, and safe while frames are in flight. The gap is assets, below. [C]
* **Loading**: synchronous. A scene is read, its light traced and its navmesh built inside `OnRuntimeStart`; meshes and
  textures load when the renderer first meets them (`SceneRenderer.cpp:1440`, `:1557`). There is no loading screen. [C]
* **Scene files** carry a version and refuse newer ones, but no code converts older ones. It has not hurt yet,
  because the generator rewrites every scene. [C]
* The command server listens only on 127.0.0.1 and lives in the editor; the shipped runtime has none. [C]

### Tests

16,400 lines of tests against 30,000 of engine. What they protect well [C]:

* the perception formulas and scenarios, and the levels' behaviour with the real scripts;
* agreement between the picture and the guards for bounce light, grime, wetness, decals, fog and room light, by
  drawing a scene and comparing it with what perception reads;
* that every scene of the slice loads, plays and answers its drive.

What nobody checks:

* **How the picture looks.** There are no reference images. The renderer tests check that something is lighter or
  darker; a scene can become ugly with everything green.
* **Sky light with a sky map.** The one kind of light whose agreement is untested is the one that disagrees (problem 2).
* **Speed.** Budgets are checked only when a drive runs in a window on a real GPU; CI has neither.
* **Direct3D 12 on a real card**, long sessions, memory over time, how anything sounds, the editor beyond starting.

### Dependencies

Pinned to exact versions; looked up on GitHub on 2026-12-23. [M]

| Library | Pinned | Licence | Last commit | Risk [J] |
|---|---|---|---|---|
| NVRHI (graphics) | `bf0bbd9b`, patched | MIT | 2026-11 | Medium: everything drawn goes through it, one company's project, no releases used |
| Jolt (physics) | 5.5.0, patched | MIT | 2026-12 | Low |
| EnTT (entities) | 3.16.0 | MIT | 2026-12 | Low |
| Lua | 5.4.7 | MIT | 2026-12 | Low |
| **sol2** (Lua binding) | 3.5.0 | MIT | **2025-03** | Medium: 21 months without a commit, 315 open issues, the whole Lua API is written in it |
| miniaudio | 0.11.26 | public domain or MIT-0 | 2026-10 | Low |
| Recast/Detour | 1.6.0 (2023) | Zlib | 2026-02 | Low |
| Dear ImGui, ImGuizmo | 1.92.9, `105e4fd` | MIT | 2026-12, 2026-11 | Low, tools only |
| GLFW, GLM, cgltf, stb, nlohmann/json, doctest | pinned | Zlib, MIT, public domain | 2026 | Low |
| bc7enc_rdo | `b9438627` | MIT or public domain | 2026-07 | Low |
| MoltenVK (Mac only) | through the LunarG SDK 1.4.363.1 | Apache 2.0 | 2026-10 | Medium: newer SDKs ship another driver in its place (`docs/macOS.md`) |

The patches are small: Jolt compiled with precise floating point (`/fp:fast` broke ragdoll hinges), and NVRHI kept from
asking for mesh-shader commands on drivers that crash (Intel Xe). All licences allow a commercial game. The repository
has no list of third-party notices, which a release needs. Among the assets, nine sound records are marked
`commercial_use: false` (the ElevenLabs crossbow) and must be replaced or licensed. [C]

### The ten biggest problems

Most serious first. The order is a judgement.

| # | Problem and effect | Evidence | To fix |
|---|---|---|---|
| 1 | **The target was never measured.** High's budget, "23 ms of the M1 Pro's GPU", is worked out from data sheets, "within 20-30%". Every quality decision since #123 rests on it. | [C] `docs/Rendering.md:8-11`, `docs/research/StressTest.md:242`; CI uses WARP | S to measure once there is such a PC (the owner has none); the result may cost M-L |
| 2 | **Guards and the screen see different sky light.** With a sky map, the screen uses the map's light and the guards `AmbientColor` times the map's intensity, two unrelated numbers. Known since #93, still there. Dark places look brighter to the player than to guards; since guards judge contrast, the effect on being seen is smaller than the ratio, but it was not measured. | [M] `NightSky_1k.hdr` taken through the steps of `shaders/IBL.hlsl` on the CPU (its clamp included): 0.089 on a floor, 0.046 on a ceiling, 0.23-0.64 on walls facing the four axes, against the guards' 0.0062 in Mission1, the manor and the street (`EnvironmentIntensity` scales both). That is 14x, 7x and 37-104x; in the tavern 9x, 4x and 22-62x. Not read back from the GPU; [C] `AI/LuminanceProvider.cpp:122`, `shaders/Lighting.hlsli:288-303` | S-M for the code, M with new playtests of every level |
| 3 | **Assets are never unloaded.** A cache for the whole process is emptied only by an editor command or a changed file. Memory grows with every new scene; the full mission has more and larger ones. | [M] section 5; [C] `Asset/AssetManager.cpp:176-210`, `SceneRenderer.cpp:2168-2177` | S-M |
| 4 | **Loading blocks the game.** A door between scenes freezes the picture, and a texture first needed by a guard's eyes is decoded inside perception. | [M] section 5; 13 ms spike, gone in the same process's second run; [C] `AI/AlbedoCache.cpp:40` | M (loading ahead on a thread, a loading screen) |
| 5 | **CI slows every change.** 12 minutes in week 46, 127 in week 52; six of the last 14 runs on `main` did not end green (three failed, three cancelled), partly for lack of a Mac runner. | [M] GitHub Actions, 319 runs | S-M (fewer drives per run, or a machine with a GPU) |
| 6 | **One thread for everything.** Fine on this Mac, where the GPU is the limit; on a PC with a fast GPU and an older processor, drawing's 3-7 ms of CPU becomes the limit. | [M] section 5; [C] `Core/Application.cpp` | L |
| 7 | **The renderer has no passes.** All state in one struct, one 703-line function. Costs little today, more with every full-screen effect. | [C] `SceneRenderer.cpp:2155-2857` | M; L for a render graph |
| 8 | **Nobody would notice an uglier or slower picture.** No reference images, no timing in CI. | [C] `PenumbraTests/src/RendererTests.cpp` | S-M |
| 9 | **Fog of war paints black patches over lit scenes** (section 3). What the thief cannot see keeps 22% of its brightness, behind every post and sign. A design choice, but it is the strongest flaw in the street's screenshots. | [M] pictures below; [C] `Components.h:595`, `shaders/Post.hlsl:227-233` | S to tune, M for another look |
| 10 | **Guards' cost is measured but not written down.** Each system's time is shown in F3 and missing from `--perf-out`, so no benchmark can catch perception or scripts getting slower. | [C] `Debug/PerformanceMonitor.cpp`, `PerformanceLogLine` | S |

Smaller: lights over 256 are dropped without a message, in the order of the registry (`SceneRenderer.cpp:1783`); the
stress test already has 182. The player's jitter (Roadmap, "Known bugs") is still not reproduced. `Components.h` rebuilds
nearly everything.

## 3. Light, shadow and fog

"M1 Pro" asks whether the effect fits the 16.7 ms frame on Medium. The room left there is about 2-4 ms of GPU in the
tavern and 7 in the street [M]; whether an effect fits is [J]. "Guards" asks whether they must see it for the game to be fair.

| Effect | State | What is there, what is missing | To add | M1 Pro | Guards |
|---|---|---|---|---|---|
| Volumetric fog | **Present** | 160 x 90 x 64 cells, height fog, lamps glow in it, blended over time (`Fog.hlsl`) | | 0.1-0.3 ms [M] | Yes, they do |
| Shadows in the fog | **Partial** | From lamps with shadow maps; one sample each. Lamps without a map shine through walls, dimmed (`Fog.hlsl:158`), and maps that only High draws are left out on purpose (`:160`) | S | Yes | Yes; walls always block for them |
| Local fog | **Present** | Up to 32 boxes and spheres, tinted, glowing, or clearing fog from rooms | | Yes | Yes, they do |
| Moving fog | **Missing** | Density has no noise or wind; a gas cloud only grows and fades. Roadmap F2/F3 | S-M | Yes, about 0.1 ms | Yes for thick banks |
| Light shafts | **Partial** | They come out of fog plus shadows, for the moon and for lamps with maps. The coarse grid blurs narrow ones; no window patterns | S-M for patterns | Yes | Only if they light the thief |
| Shadows softer with distance | **Partial** | The moon and spotlights: yes (`Lighting.hlsli:91-123`). **Torches, lanterns, candles: no**, one fixed softness (`:160-182`). This game is lit by torches | S-M | Probably: 16 more samples per lamp; lighting is already the largest pass | No |
| Contact shadows | **Present** | 25 cm, the strongest lamp only, at half resolution; characters take none | | 0.3-0.6 ms (#118) | No, documented |
| Indirect light | **Partial** | One room volume of probes traced at the scene's start; still lamps only; none outdoors; doors do not change it. **Only the tavern uses it** | S per room to switch on; L for all scenes and moving light | Yes, 0.1 ms (#126) | Yes, they do |
| Ambient occlusion | **Present** | Two scales, dims lamps too | | 1.2 ms with contact shadows [M] | Partly |
| Reflections | **Missing** | Only the night sky's map. Wet cobbles show lamps' highlights, never the lit window or house above them; copper and pewter reflect a sky they cannot see | M-L (screen-space, or probes baked once) | Screen-space 1-2 ms: the street yes, the tavern doubtful | No |
| Particles | **Missing** | No system at all. Fire is a drawn shape; smoke is one unlit sphere per cloud, each a full-screen pass (`Effects.hlsl:13-45`). No sparks, rain or dust: the storm is only light and sound | M for sparks and rain, L lit by lamps | Yes in hundreds | Smoke yes; rain dims sight |
| Eye adaptation | **Missing** | A fixed `Exposure` per scene (`Post.hlsl:226`). The guards' eyes adapt, the player's do not | S-M | Yes | They have their own; it must not let the player see what they cannot |
| Area lights | **Missing** | Lamps are points; a hearth or window lights like a bulb | M | Doubtful with many lamps | The falloff must be mirrored |
| Ray tracing | **Missing** | The device can report support (`RenderDevice.cpp:289`), nothing uses it | L | No | No |
| Tone curve, grading, bloom | **Present** | Grading is set in the tavern's preset and others | | Yes | No |

### The engine or the content?

Screenshots from this review's drives, High, 1600 x 900, `9b18581`.

![The tavern](engine_review/tavern.jpg)

*The tavern (`Drives/Tavern.jsonl`).* Light is what works best: warm pools, soot, shaded corners, copper that shines.
**Content:** one large-stoned texture repeats on every wall, and its outlines read as drawn; chunky
tables; smooth, stylised people beside rough stone; a flat blue window. **Engine:** torch shadows equally soft at any
distance, no local reflections in the copper, no sparks or smoke over the hearth.

![The street](engine_review/street.jpg)

*The street (`Drives/Street.jsonl`).* The fog's glow round the lantern and the wet cobbles carry it. **Content:** four
lanterns and two or three small lights for the whole lane, so half the picture is flat brown fog; ivy made of large
loose squares; walls without depth. **Engine:** the puddles mirror no house or window, fog does not move. The **black shapes** behind
the sign, under the jetty and beside the pillar are neither light nor models:

| Fog of war on | Fog of war off |
|---|---|
| ![on](engine_review/street_fow_on.jpg) | ![off](engine_review/street_fow_off.jpg) |

*The street looking north, High, the same place 0.6 s apart; the component was switched off for the running scene only.*
The black tower in the sky and the black teeth under the jetties are the fog of war: places the thief's eye cannot
reach though the camera sees them. [M] The mask multiplies the finished pixel (`Post.hlsl:227-233`), so it also
darkens the lit fog hanging in front of the hidden wall, and turns a hazy grey tower black. [C] In clear air the
effect is mild; in a foggy street it is the first thing one sees. Darkening only the surface and keeping the haze would
be a small change. [J]

![The manor](engine_review/manor.jpg)

*The manor's garden (`Drives/Slice.jsonl`).* The blockout: plain boxes and two white rectangles for windows. It says
nothing about the engine: its final look is packages 5 and 6 of the slice.

**In short [J]:** new engine effects would add to the tavern and the street, but the larger share of the distance
to the concept art is models, texture scale and variety, faces, and more lamps placed with intent. Three cheap changes
outside the art would show at once: the fog of war's look, torch shadows softening with distance, and bounce light
in more rooms than one.

## 4. AI and perception

### What it depends on

A guard compares the brightness of the thief with what is behind him. Three layers [C]:

1. **The formulas** (`AI/PerceptionModel`, 350 lines): contrast, adaptation, thresholds, the size of the figure, hearing.
   No scene, no physics.
2. **The senses** (`AI/PerceptionSystem`, 1,130 lines): who looks when (10 times a second, in turns), sight lines,
   suspicion, noises, touch, bodies, arrows. Needs entities and physics.
3. **The light meter** (`AI/LuminanceProvider`, 525 lines): how bright a point is, worked out on the CPU without the
   renderer. This is what ties the guards to Penumbra's picture.

The light meter copies the shaders' mathematics:

| It uses | For | Its twin on screen |
|---|---|---|
| `Scene/LightUtils.h` | a lamp's falloff, cone, flicker | `Lighting.hlsli:7-23` |
| `Scene/FogUtils` | how fog dims and glows | `Fog.hlsli`, `Fog.hlsl` |
| `Scene/RoomUtils` | which room a lamp lights, sky light indoors, grime | `ViewBindings.hlsli` |
| `Scene/BounceLight` | light off the walls, the same probes | `FillAt` in `ViewBindings.hlsli` |
| `DecalUtils`, `WetnessUtils`, `VariationUtils` | how dark a surface is here | `Mesh.hlsl` and its includes |
| `AlbedoCache` | a texture's mean colour | the textures |
| physics rays | shadows, leaves | shadow maps |

### In a foreign engine

The interface is ready: `LuminanceProvider` is abstract, with eight functions. Formulas, senses and tests of formulas
would move. To keep "guards see what the player sees", these must be built again:

* **all of layer 3**, for that engine's own falloff, fog, exposure and bounce light. Penumbra's formulas fit only
  Penumbra's lights;
* or a **measurement of the drawn picture** (small light probes at the thief and behind him), which follows any
  renderer but arrives a frame or more late and needs a picture where the player does not look;
* sight rays, foliage's density and the mean colours of materials;
* **the agreement tests** (section 2), without which the two drift apart unnoticed, as the sky light did here.

Size: M-L, mostly comparing and tuning. [J]

### What guards cost

The repository's benchmarks fix the number of guards at 8 and 10, and `--perf-out` leaves perception out. So a small
program outside the repository was linked with the release library. *Lab* repeats the repository's own benchmark scene
(12 torches, the thief walking in front of everyone; 3,600 frames). *Mission1* and *Stress* are the real scenes with
their scripts; there the thief stands at the start and few guards see him; 1,800 frames; the levels have 13 guards, the
14th is a copy. Milliseconds a frame [M]:

| Guards | Lab, no fog: average / 95% | Lab, fog | Mission1 | Stress (182 lights) |
|---|---|---|---|---|
| 1 | 0.005-0.007 / 0.02 | 0.006 / 0.02 | 0.038 / 0.06 | 0.083 / 0.12 |
| 5 | 0.012-0.014 / 0.06 | 0.018 / 0.09 | 0.050 / 0.12 | 0.100 / 0.21 |
| 10 | 0.022 / 0.10 | 0.032 / 0.17 | 0.065 / 0.20 | 0.117 / 0.31 |
| 14 | 0.029 / 0.14 | 0.043 / 0.23 | 0.085 / 0.26 | 0.140 / 0.38 |

* The cost grows evenly, by 0.002-0.004 ms a guard. In a big scene the fixed part dominates: about 0.03 ms in
  Mission1, 0.08 in Stress, probably from going through all the lights for every sample. [J]
* The repository's benchmark gives 0.037 ms for 10 guards in fog; `docs/Perception.md:350` says 0.035. The documents are right.
* One frame took 12.7-14.5 ms in both levels, once per process, and not in a second run of the same process. The likely
  cause is a texture decoded inside perception (`AlbedoCache.cpp:40`, problem 4). The program draws nothing; in the game the
  renderer has usually loaded the texture before, so the stall should be rarer there. [J]
* Not covered: many guards looking at the thief at once in a real level, and guards' scripts and path finding, which
  belong to other systems' times.

## 5. Performance on the M1 Pro

### The drives

Medians over a drive; two series. Loading and screenshots are in the drive, so its worst frames are not the game's. [M]

| Drive | Level | Frame | GPU | CPU drawing | Game | Draws | Graphics memory, max | Peak RAM (resident / footprint) |
|---|---|---|---|---|---|---|---|---|
| Tavern | Medium | 14.8, 13.8 ms | 14.2, 12.8 | 5.6, 4.2 | 0.3 | 832 | 682, 704 MB | 766 / 1,363 MB |
| Street | Medium | 10.0, 9.0 | 9.7, 8.7 | 3.4, 3.7 | 0.3 | 574 | 774, 796 | 848 / 1,521 |
| Slice | Medium | 12.6, 12.9 | 8.3, 7.7 | 2.5, 7.5 | 0.3-0.4 | 114 | 755, 779 | 858 / 1,495 |
| Tavern | High | 20.3, 19.0 | 20.1, 18.9 | 4.7, 5.1 | 0.3 | 1,109 | 1,164, 1,186 | 773 / 1,842 |
| Street | High | 14.4, 13.2 | 14.0, 12.7 | 3.7, 3.6 | 0.3 | 597 | 1,351, 1,373 | 856 / 2,085 |
| Slice | High | 16.0, 16.7 | 11.8, 11.3 | 3.5, 3.2 | 0.4 | 115 | 1,377, 1,374 | 882 / 2,114 |

All twelve drives passed, with their budgets. The budget steps' own numbers: the tavern 13.9-15.1 ms on Medium
(limit 20), 19.1-20.3 on High (25); the street 9.1-10.1 (13) and 13.8-14.9 (25). The documents say 13.2, 18.9, 9.4 and
14.6: they hold within this review's spread. The slice's half-second samples mix four scenes and their loading, so its median says little.

On Medium the tavern leaves 2-4 ms of the 16.7. On High it does not reach 60 frames on this Mac, as planned.

GPU time by pass, medians, first series, ms [M]:

| | Shadows | Fog | Depth | AO and contact | Lighting | Everything after |
|---|---|---|---|---|---|---|
| Tavern, Medium | 3.47 | 0.13 | 0.36 | 1.15 | 3.98 | 1.85 |
| Street, Medium | 2.18 | 0.33 | 0.24 | 1.21 | 2.50 | 1.67 |
| Tavern, High | 4.83 | 0.13 | 0.41 | 1.47 | 7.74 | 1.83 |
| Street, High | 3.47 | 0.31 | 0.28 | 2.08 | 4.65 | 1.75 |

The passes add up to less than the whole GPU time (10.9 of 14.2 ms in the tavern on Medium). About 3 ms belong to no
timer. Finding out where they go would come before any optimisation. Shadows and lighting are two thirds of what is timed.

### The mission and the stress test

`BackLanes`, seed 1, Medium (the default). The older columns come from `StressTest.md`: its first baseline (`dfb34e9`,
2026-12-10) and its last run, after levels of detail. Much changed in between (the lamps' shadows, temporal
anti-aliasing, Medium's 75% picture), so the columns show where the engine stands, not what one change did.

| | Mission1, 12-10 | **Mission1, now** | Stress, 12-10 | Stress, levels of detail | **Stress, now (first 308 s)** |
|---|---|---|---|---|---|
| Frame (median) | 13.7 ms | **9.1 ms** | 17.0 ms | 11.5 ms | **12.8 ms** |
| Frame (95%) | 25.0 | **10.8** | 19.1 | 14.6 | **15.2** |
| GPU | 13.2 | **8.9** | 16.8 | 11.3 | **12.3** |
| Game update | 1.1 | **1.1** | 1.2 | | **1.2** |
| CPU drawing | 4.4 | **3.2** | 10.1 | 6.5 | **7.4** |
| Draw calls (median) | 2,178 | **170** | 11,634 | 1,992 | **1,420** |
| Lamps in view without a shadow map (max) | 10 | **4** | 139 | | **63** |
| Graphics memory (max) | 740 MB | **656 MB** | 758 MB | | **655 MB** |
| Resident RAM (max) | | **574 MB** | | | **651 MB** |
| Half-second samples over 16.7 ms | | **1 of 416** | | | **1 of 467** |

* **Mission1 is a full route** of 379 s. The bot was seen in the manor (`detected`), which the benchmark allows.
* **Stress is a part of the route.** After 310 s of play the owner's picture studio began enlarging a picture on the
  same GPU: frames went from 13 to over 100 ms and the game's memory was pushed out. The run was stopped and only the
  samples before that are used; Mission1 cut at the same moment gives 9.2 ms, so the cut hardly moves a median. The
  last part, the manor's upper floor, is missing.
* The stress test is 1.3 ms slower than in its last documented run, which is within the spread seen between this
  review's own runs. It does not show that anything got slower.
* On this content the drawing's CPU time (7.4 ms) is over half the frame, the first sign of problem 6.

### Memory and loading

The same scene alone and at the end of a route, Medium [M]:

| Scene | Alone: graphics / resident | Reached through others | Difference |
|---|---|---|---|
| The manor | 524 / 498 MB | 689 / 834 MB (menu, tavern, street) | +165 / +336 MB |
| The street | 648 / 587 (start of its drive) | 774 / 846 (after the tavern) | +126 / +259 |

The resident numbers include up to about 25 MB from the drives' screenshots. High keeps 1.2-1.4 GB of graphics memory.

From starting the program to closing it after one frame, three runs with files already in the system's cache [M]:

| Menu | Manor | Mission1 | Street | Stress | Tavern |
|---|---|---|---|---|---|
| 1.0 s | 1.7 s | 1.8 s | 1.9 s | 1.9 s | 2.3 s, 0.9 of it the bounce light |

The empty menu already takes 1 s, so a scene costs 0.7-1.3 s. Going from the menu into the tavern inside the game froze
one frame for 1.3 s. The light of a room is traced again at every visit. The first run after new textures also
compresses them (about 3 s for 34, `Roadmap.md`), which did not enter these numbers.

### What this Mac cannot tell

| Not checked | Risk |
|---|---|
| Direct3D 12 on a real card | **High.** The game ships there. WARP proves the picture, not speed, drivers or memory |
| An RTX 3060 at 1080p | High's whole budget is an estimate |
| AMD and Intel cards | One Intel crash is already patched in NVRHI; others are unknown |
| An older processor | Drawing takes 3-7 ms of one thread here, and this Mac's cores are fast |
| Ray tracing | Nothing is built, so nothing depends on it |
| A slow disk or a first start | Loading here used cached files |

## 6. Is it Sisyphean work?

### Where the work went

**Rule.** Every change on `main` counts once, by what the owner would have if the rest of it were thrown away:
*engine* (C++, shaders, build, platforms), *tools* (editor, debugging, generators, labs for assets, playtester), *assets*
(textures, models, sounds and showing them), *game* (rules, guards' behaviour, levels, missions, the look of a place),
*documents*. The first commit counts as engine. [M]

| Week (from) | Engine | Tools | Assets | Game | Docs | All | CI, median |
|---|---|---|---|---|---|---|---|
| 46 (11-09) | 10 | 2 | 0 | 12 | 0 | 24 | 12 min |
| 47 (11-16) | 4 | 3 | 3 | 3 | 2 | 15 | 12 |
| 48 (11-23) | 5 | 7 | 3 | 2 | 1 | 18 | 14 |
| 49 (11-30) | 5 | 3 | 16 | 2 | 0 | 26 | 49 |
| 50 (12-07) | 9 | 2 | 2 | 1 | 0 | 14 | 83 |
| 51 (12-14) | 14 | 1 | 5 | 6 | 0 | 26 | 105 |
| 52 (12-21, three days) | 5 | 0 | 0 | 2 | 0 | 7 | 127 |
| **All** | **52** | **18** | **29** | **28** | **3** | **130** | |

**Disputed.** #5, #9, #12, #13 and #20 (game rules with much C++) count as game; as engine they would make 57.
#35, #37, #47, #68, #78 and #84 (what guards see, gas, pictures on the HUD) count as engine; as game they would leave
46. The labs #8, #19, #25 and #69 count as game, though nobody plays them in the mission. The street's dressing
(#114-#117) counts as game and could be assets. No reading takes the engine below a third.

What a player of the first mission meets came in about a dozen of the 130: #14, #18, #52, #87, #103, #112, #114-#117,
#128, #129. [J]

### Repairs and work done twice

* **Mostly repairs**: #1, #4, #5, #16, #20, #36, #42, #53, #111: 9 of 129, and only two (#53, #111) after 11-25.
* **Shadow maps, four passes** at one matter: #42, #53, #89, #127. Each answered a new measurement; none undid the last.
* **Bounce light**: the even fill (#105, 12-18) was replaced by probes (#126) four days later.
* **The street**: shutters, pipes and ivy placed by hand (#114-#116), then placed again by rules (#120) a day later.
* **Characters**: KayKit (#7) replaced by Quaternius (#59) after three weeks.
* **The mission**: the 38,600-line blockout (#52) left the menu in #128 for a shorter route. It still serves the tests.
* **Tried and dropped** before merging, with numbers written down: swaying flames, fewer distant shadow samples, a finer
  fog grid, contact shadows inside the lit shader. Each cost part of a day and left a documented answer.

Nothing merged was later reverted as a whole.

### Does a feature cost more now?

| | Week 46 | 47 | 48 | 49 | 50 | 51 | 52 |
|---|---|---|---|---|---|---|---|
| Lines per engine change (median, with tests) | 924 | 555 | 199 | 384 | 376 | 169 | 346 |
| C++ and shader lines added / removed, all changes | 25,704 / 725 | 2,186 / 289 | 2,332 / 414 | 2,171 / 198 | 2,365 / 408 | 2,246 / 208 | 1,718 / 190 |

The writing did not get dearer: about 2,200 lines a week, 9 to 18% of that removed (3% in the first week). **The waiting did**: CI grew
tenfold. Lines are a poor measure of effort, and the history does not record hours, so this cannot show an effort hidden
in long sessions. [M] / [J]

### What the engine still owes the game

| Needed for the vertical slice | State |
|---|---|
| Checkpoints | Done in #130, after the audited commit |
| Frame rate on Windows | Not measured; possibly work |
| Hiding the debugging HUD (it is in every screenshot) | S |
| A loading screen or a hidden load at the three doors | S-M |
| Music following the danger | S-M, mostly Lua |

| Needed for the full first mission | State |
|---|---|
| Unloading assets | Problem 3 |
| Houses hiding houses (occlusion culling) | On the roadmap, M-L; its gain is not measured yet |
| Townsfolk in number | Drawn and simulated today at about 13 |

| Nice, not needed | |
|---|---|
| Reflections in puddles, moving fog, particles beyond sparks, area lights, ray tracing, a render graph | They make a finished place better; no package of the slice waits for them |

## 7. What can be carried away

"As is": the file or code works elsewhere unchanged. "Converted": a script or an adapter does most of it.

| Element | Size | How | Notes |
|---|---|---|---|
| Models | 487 `.glb`, 56 MB | As is | glTF is read everywhere; `_lod1`, `_col` and material variants are conventions to map again |
| Characters, animations | among them, one skeleton | As is / converted | Clips and face shapes are in the glTF; layers, sockets and looks live in Lua and the scene builder |
| Textures | 242 `.png`, 263 MB | As is | Packed as glTF does; height sits in the red channel of the roughness texture |
| Sounds | 86 `.wav`, 239 MB | As is | Nine records non-commercial (section 2) |
| The sky | 1 `.hdr` | As is | CC0 |
| Scenes | 19 JSON files, 7 MB | Converted | Plain data with 38 component types; transforms, meshes and lights map well. Lamp brightness, rooms, fog and decals must be tuned again |
| `BuildDemoProject.py` | 4,209 lines | Converted | The levels' real source. Its layout logic stays, its last step writes another format |
| Lua scripts | 56 files, 6,838 lines | Converted or rewritten | Ordinary Lua over about 150 engine functions. With Lua inside the other engine, that API is rebuilt; without, all is rewritten. The labs and tests (a third) need not go |
| Perception formulas | 350 lines | As is | C++ with GLM only; `Components.h` must be trimmed |
| Perception system | 1,130 lines | Converted | Swap entities, rays and events |
| The light meter | 525 lines, plus about 1,500 in `Scene/*Utils` and `BounceLight` | Rewritten | Section 4 |
| Hearing | inside the above | Converted | 0-10 loudness and masking are plain rules; walls need rays |
| Navigation | 876 lines | Rewritten | Recast/Detour is common; the steering is small |
| Act/React (stims) | 332 lines | Converted | Small and self-contained; the rules live in the scenes |
| Fog of war | 335 lines and two shaders | Rewritten | The coverage formula carries over, the eye's depth map does not |
| Playtester | `Bot.lua` 733 lines, routes, `Tools/Playtest` 701 | Converted | Reports and comparisons stay; the bot needs the new API and a fast headless run |
| Drives | 10 `.jsonl` | Converted | Steps are simple; their checks are Lua |
| Python tools | about 10,000 lines: AssetGen, AudioGen, PropGen, ArtStudio, AssetLibrary; 2,371 of `ImportCharacters.py` | As is | They write PNG, WAV and glTF and do not know the engine; only their previews do |
| MCP and automation | 2,880 lines | Rewritten | The commands' design carries over; every one of them calls Penumbra |
| Renderer and shaders | 6,551 + 2,596 lines | Left behind | The looks' settings (presets, scene standards) are useful as notes |
| Editor, runtime, debugging tools | about 5,000 lines | Left behind | |
| Tests | 16,440 lines | Partly | Scenarios are worth more than the code; formulas' tests move with them |
| Design, research, decisions | `docs/` | As is | |

## 8. The road to Steam and consoles

| What | State | Evidence [C] | Size |
|---|---|---|---|
| Gamepad | Missing. Scripts ask for keys by name, so an action layer comes first | `Core/Input.h` knows keys and a mouse only | M |
| Key binding | Missing | `input.key_pressed("F")` in the scripts | S-M, with the layer above |
| Settings screen | Missing. The quality level can be changed only in the developer panel | `Core/UserSettings.h`: UI size, picture scale, quality | M |
| Full screen, resolution, monitor | Missing; a window only | `Core/Window.cpp` never asks for a monitor | S |
| Volume | The engine can (`AudioScene.h:37`), the player cannot | | S |
| Pause menu | Missing; Esc frees the mouse | | S |
| Saved game | Missing. Checkpoints (#130) live in memory only | `docs/research/VerticalSlice.md`, package 3 | M for progress, L for the middle of a mission |
| Translation | Missing; English text sits inside scripts, about 40 drawing calls. The font has Polish letters | `ui.text` in `Assets/Scripts` | M |
| Subtitles and accessibility | Missing | | S-M |
| Installer | Missing, and Steam needs none; `ProjectExporter` makes a ready folder | `Project/ProjectExporter.h` | S for a depot script |
| Signing (Windows), notarisation (Mac) | Missing; the Mac has no app bundle either | | S and M, plus paid certificates |
| Crash reports | Half: a stack and a minidump stay on the player's disk, nothing sends them | `Core/CrashHandler.cpp` | S-M, with consent and symbols kept |
| Steamworks: overlay, achievements, cloud | Missing | | S-M after saving exists |
| Third-party notices | Missing | section 2 | S |
| Steam Deck | The Vulkan backend exists; Linux was never built. The Windows build may run through Proton, untested | | S to try, M for a Linux build |
| Assets packed or protected | Missing; the export is loose files | `ProjectExporter.cpp:76` | S-M |
| **Consoles** | Missing at every level | see below | L, each |

**Consoles.** Entities, perception, stims, Lua and Jolt are plain C++ and should follow. Each console needs its own
version of NVRHI's backend (the public one has D3D11, D3D12 and Vulkan), a replacement for GLFW, audio output,
storage, controllers and users, its certification rules, a developer's agreement and a development kit. One Xbox-like
D3D12 path is closest. Nobody can test any of this today, so the size is a guess beyond "large". [J]

## What could not be checked

* **Direct3D 12 on any real card, and the RTX 3060**: no such machine here.
* **Ray tracing**: nothing is implemented to measure.
* **Clean conditions**: battery power and other apps open. The owner should repeat the drives on mains power with
  nothing else running before treating a difference under 1.5 ms as real.
* **Perception with everybody watching the thief in a real level**: needs a scripted scene or perception in `--perf-out`.
* **What the sky light's disagreement does to being seen**: the light was compared, not the detection. It needs a playtest with
  the two made equal, which is an engine change.
* **The 3 ms of GPU time outside the timers**: needs more timers.
* **Memory over hours, a first start from a cold disk, sound quality, the editor in daily use**: not tried.
* **Hours of work per feature**: the history has dates, not hours.
* **Whether CI compares Direct3D 12 with Vulkan**: the test skips itself without a Vulkan device, and the logs of passing
  tests do not say (`RendererTests.cpp:1263`).
* **The end of the stress test's route**: another program took the GPU after 310 s (section 5).
* **Checkpoints (#130)** and the catacombs' final look (#131, open): newer than the audited commit, not reviewed.
