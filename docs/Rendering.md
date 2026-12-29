# Rendering notes

How the renderer treats what it is given, where that is not obvious from the components (`docs/Components.md`).

## Quality levels

`Renderer/RenderQuality.h`: Low, Medium, High, Ultra. The owner's decision (2026-12-20): the game targets an
**RTX 3060 at 1080p** for High at 60 frames a second; the owner's M1 Pro plays Medium at 60 at 1600 x 900. With no 3060
to measure, High's budget is translated to the M1 Pro: the 3060 has about twice its GPU (12.7 against 5.2 TFLOPS, 360
against 200 GB/s) and 1080p has 1.44 times 1600 x 900's pixels, so 60 frames on the 3060 at 1080p is about **23 ms of the
M1 Pro's GPU at 1600 x 900** (an estimate within 20-30%: MoltenVK against D3D12). Medium's are the renderer's defaults.

| Level | Sun's maps (cascades, reach) | Spot / point maps | Fog grid | Shadow maps' memory | Edges | Scene drawn at |
|---|---|---|---|---|---|---|
| Low | 1024 (3, 40 m) | 512 / 128 | 120 x 68 x 48 | about 80 MB | edge smoothing | 100% |
| Medium | 2048 (4, 60 m) | 1024 / 256 | 160 x 90 x 64 | about 300 MB | temporal anti-aliasing | 75%, upscaled |
| High | 3072 (4, 80 m) | 2048 / 512 | 160 x 90 x 64 | about 800 MB | temporal anti-aliasing | 100% |
| Ultra | 4096 (4, 100 m) | 2048 / 512 | 240 x 135 x 96 | about 1 GB | temporal anti-aliasing | 100% |

The level is the user's (`Settings.json` `Quality`, F3/F4 panel "Picture quality", `--quality` for one run);
`SceneRenderer::SetQuality` remakes the shadow maps and the fog's grid (every lamp's map is drawn again once). Only
the picture changes: the guards read the shared light, fog and room math, never a map's resolution, and the player's
fog of war (`EyeMapResolution`) is the same at every level. On the M1 Pro High costs about 1 ms more than
Medium drawn full size (4-5 ms more than Medium upscaled) and looks nearly the same as Medium in the tavern and the street: it is where the coming work goes. From High up every
torch casts its shadow ("Lamps' shadows" below). A finer fog grid costs 1.4 ms and shows nothing: High against Ultra
from the start of six scenes (MoodLab, Stealth, Mission1, SightLab, Cloister, Street) differs by 5 of 255 at most, so
only Ultra has it. Each scene's drive budgets Medium and High (`docs/Automation.md`).

## Lamps' shadows

A lamp with `CastShadows` has a shadow map at every level (`Renderer/ShadowSlots.h`, 32 point and 8 spot maps, kept
between frames; `docs/Components.md`). A point light with `HighShadows` instead gets one from High up, from the maps the
others leave; when none is left it shines unshadowed, as on Medium. The guards see the same at every level: walls always
block a lamp for them, and a `HighShadows` map does not shadow the volumetric fog (`CSFogScatter`), which they see
through. `--debug-ui nohighshadows` to compare.

* **In the tavern** (every torch, the bar's candles and the small tables'; M1 Pro, High, 1600 x 900): about 2 ms of GPU.
  Benches, stools and shelves shade what is behind them, and the candles no longer shine through the tables and the
  counter onto its foot (on Medium they do). The shadows of the last stub and the mantel's candles would hardly be seen. **In the street** (all four lanterns): 12.7 -> 13.4 ms.
* **What people walking about cost.** A map is a still layer copied, with the moving bodies drawn over it. Only the
  faces of the cube somebody is in, or has just left, are copied, and a body's opaque parts (clothes, hair, belt) that
  follow each other in its index buffer are one draw. In the tavern on Medium: 1830 -> 880 draws, the frame
  15.3 -> 13.2 ms.

## Texture compression

Textures are block-compressed on the GPU (A6 in `docs/research/MissionOne.md`): a quarter of the memory of 8-bit RGBA,
and a quarter of the bandwidth when a pixel samples them.

| What the texture is | Format | Where it comes from |
|---|---|---|
| Colour: albedo, emissive | BC7, sRGB | `Material.AlbedoTexture`, `EmissiveTexture`, a glTF's base colour and emission |
| Data: metallic, roughness | BC7, linear | `Material.MetallicRoughnessTexture`, a glTF's metallic-roughness |
| Normal map | BC5 (x and y; the shader rebuilds z) | `Material.NormalTexture`, a glTF's normal texture |
| The HUD's pictures and font, the sky's map (HDR) | uncompressed | |

* **Made once, then cached.** A texture is compressed with its whole mip chain the first time it is drawn, on every
  core (`Asset/TextureCompression.h`, the encoders of bc7enc_rdo), and written to the project's `.cache/Textures`
  (not committed), named by a hash of its pixels and its use. Later runs read the file: the stress test loads in 1.2 s
  with the cache and 4 s without it (34 textures, about 80 ms each on the M1 Pro). Changing a PNG changes its hash, so
  it is compressed again; old files are left behind (delete the folder to clear them). A damaged file or one written
  by another version of the encoder (`TextureCompression::Version`) is compressed again and rewritten.
* **Exported games** take the cache with them (`ProjectExporter`): textures drawn on the exporting machine are not
  compressed again on the player's.
* **Not compressed**: textures whose sides are not multiples of 4 (the GPU's rule for a compressed top level), HDR
  textures, and every texture on a GPU that cannot sample BC7 and BC5 (a warning in the log; every D3D12 GPU, WARP and
  Apple silicon can).
* **Normal maps** are read from red and green only, in every format: an 8-bit normal map's blue is rebuilt too.
* **Cut-outs** keep their holes: BC7 stores alpha 0 and 255 exactly.
* **Perception** reads the PNG's own pixels (`TextureData::MeanColor`), never the compressed copy.
* **To compare**: `SceneRendererSettings::TextureCompression`, `--debug-ui nocompress` (8-bit RGBA, as before).

Tests: `TextureCompressionTests.cpp` (quality on a real material sheet, alpha, sizes, the cache), `RendererTests.cpp`
("Compressed textures look as the 8-bit ones").

## Edge smoothing

After the tone curve and the colour grading, `PSEdgeSmooth` (`shaders/Post.hlsl`) blurs the picture a little along
each edge its brightness shows: where the 3 x 3 neighbourhood's contrast passes a threshold, the slope of the
brightness (a Sobel kernel) gives the edge's direction, and two pairs of samples along it (half a pixel and 1.75
pixels away) are blended in by the contrast. A lone bright or dark pixel (a thin rail, a spark) is softened less, so it
does not vanish. There is no history, so nothing smears when the camera or a guard moves; what it does not fix is the
shimmer of thin detail from frame to frame. About 0.12 ms at 1600 x 900 on the Mac. It is what Low uses; from Medium up
the temporal anti-aliasing below takes its place. `SceneRendererSettings::EdgeSmoothing`, `--debug-ui noedgesmooth` to
compare.

## Temporal anti-aliasing

Every frame the camera moves by a fraction of a pixel (`Renderer/TemporalAA.h`: eight points of the Halton 2, 3
sequence, the same every run), so over a few frames each pixel sees several points of what it covers.
`shaders/TemporalAA.hlsl` blends the frame into the picture of the frames before it (the history, a tenth of the new
frame where nothing moves), following each point to where it was:

* **Motion vectors**: the prepass (`Mesh.hlsl`, `PSPrepass`) writes each pixel's move on screen since the last frame,
  from the camera then and now and each mesh's world matrix then and now (`DrawConstants::PrevWorldRow*`, kept by entity
  in `SceneRenderer`). A skinned body moves by its entity only: its limbs' own swing is caught by the next step. Where
  nothing was drawn (the sky) the camera's turn alone moves the pixel.
* **No trail**: the history is clipped to the colours of the frame's own 3 x 3 neighbourhood (in YCoCg, along the line
  to their mean), so what came into view or changed takes its new colour at once. Fast movers take more of the new frame.
  The history is sampled with a Catmull-Rom filter, which keeps it sharp frame after frame.
* **Fire stays alive**: flames change every frame and blended with the frames before they would burn dimmer and smear,
  so they are drawn over the result (into a copy, never into the history), unjittered.
* **A fresh start**: no history on the first frame, after a cut (the camera moved more than 2 m in a frame), a new
  scene, a resize or a change of quality: that frame is drawn unjittered and stands alone.

Drawn after it, unjittered: the fire, the bloom, the tone curve, the fog of war's mask and the HUD (`Effects.hlsl` uses
`ViewProjNoJitter` for world-space HUD and debug lines). Guards are untouched: it is a picture-only pass.
On from Medium up (`RenderQuality.cpp`); `SceneRendererSettings::TemporalAA`, `--debug-ui notaa` to compare. Cost on the
M1 Pro at 1600 x 900: about 0.35 ms of GPU (tavern 15.8 -> 16.2 ms, street 11.1 -> 11.5 ms, medians of A/B runs);
4 textures of the screen's size (the motion vectors, two histories, the picture under the fire), about 40 MB at
1600 x 900.

## Upscaling

`SceneRendererSettings::SceneScale` (0.5 to 1; 0.75 on Medium, 1 elsewhere): the 3D scene is drawn at that share of the
picture's width and height, and the temporal anti-aliasing gathers the full-size picture from the jittered frames. At
0.75 the scene has 56% of the pixels. Needs `TemporalAA`; without it the scene is always drawn full size.

* **Small**: the depth, normals, motion vectors, ambient occlusion, contact shadows, lighting, fog of war's mask
  (`ViewConstants::ViewportSize`, and the light clusters with it). **Full size**: the history, the fire, the bloom, the
  tone curve, the HUD and debug lines (`ViewConstants::OutputSize`).
* **The gathering** (`TemporalAA.hlsl`): each output pixel takes the drawn pixels around it by their distance, and counts
  the frame by how near the nearest one lies. The jitter runs through more points the smaller the scene (15 at 0.75, 32
  at 0.5: `TemporalJitterPhaseCount`), so every output pixel gets about eight samples of its own.
* **Textures** keep the full-size picture's detail: their gradients are scaled (`ViewConstants::TextureDetail`).
* **The depth** is brought up too (`PSUpscaleDepth`, nearest texel), so the fire, world-space HUD and debug lines still
  hide behind the scene.
* **Stills are drawn full size**: one frame has nothing to gather from, so the editor and headless screenshots use 1.
  Likewise the first frame after a cut is soft for a moment.
* Not the user's *3D resolution* (`UserSettings::RenderScale`), which sizes the whole viewport, HUD included.

On the M1 Pro, Medium, 1600 x 900 (one drive each, 2026-12-22; `--debug-ui scale100`, `scale75`, `scale67`):

| Scene | 100%: frame / GPU | 75% | 67% |
|---|---|---|---|
| Tavern | 18.4 / 17.7 ms | 15.0 / 13.7 ms | 14.1 / 12.5 ms |
| Street | 12.6 / 12.1 ms | 9.4 / 9.2 ms | 8.7 / 8.4 ms |

75% keeps the picture nearly indistinguishable from full size; 67% saves about 1 ms more and softens thin detail.

## Contact shadows

`EnvironmentComponent::ContactShadowLength` (metres, 0.25 by default, 0 off) and `ContactShadowDistance` (metres from
the camera, 12 by default; they fade out over its last fifth). The few lamps with shadow maps cannot resolve a
tankard on a table or a chair's foot on the floor, and the rest have none: a short march from each surface towards
its lamp finds what stands in the way.

* The prepass writes each pixel's view depth into the normals target's alpha (negative on characters).
* `shaders/ContactShadow.hlsl`, a full-screen pass at half resolution after SSAO (timed with it, `ssao`): for each
  texel the strongest of its cluster's lamps (attenuation, the angle, the lamp's brightness), then up to 8 steps
  towards it through the depth (a step per two pixels the ray crosses, so far rays cost one). A surface in front of
  the ray by less than `0.06 + length / 2` m shades the point; the result and the lamp's index go to an RG16F target.
* The lit pass (`Lighting.hlsli`, `ContactShadowAt`) multiplies that one lamp's light by the factor, filtered between
  the four nearest texels; translucent surfaces take none (their depth is not the prepass's).
* Characters cast contact shadows and take none: smooth normals on their low-poly curves would shade them in
  speckles. The march also fades where the lamp grazes a surface, for the same reason on pottery.
* Marching inside the lit shader for every lamp cost 1-1.5 ms even when switched off (the heavy shader's registers);
  the separate pass costs about 0.3-0.6 ms on the Mac at 1600x900, and nothing when off.
* Screen-space only: what is off screen casts none, and perception does not see them.

## Bounced light

A room with `RoomComponent::Bounce` gets its lamps' light back off its walls, floor and furniture. How much, on average,
is `RoomBox::Fill` (`Scene/RoomUtils.h`); where it falls is traced once, when the scene starts (`Scene/BounceLight.h`):

* A grid of probes about 0.75 m apart (at most 24 x 8 x 24 a room) sends 64 rays each against the still collision
  bodies. What they meet sends back the lamp's light and one more bounce, tinted by the surface's mean colour. People,
  loose things and invisible walls neither stop nor send light.
* Each lamp is traced on its own (also one that is out), so its light goes when it is put out, and follows its colour
  and strength. A lamp moved more than 0.25 m, carried, or added later lights the room evenly. A door or a wall that
  moves later does not change where the light falls.
* A probe keeps the light for six directions. The renderer packs every room's grid into one 3D texture
  (`g_BounceProbes`) and mixes three of them by the surface's normal (`FillAt` in `ViewBindings.hlsli`); perception
  reads the same grid (`BounceGrid::Sample`). A test compares the two.
* In edit mode there is no physics world to trace: the light is even until the scene runs.
* Light can leak through a thin partition inside one room by up to a probe's spacing: give each side its own `Room`.

Measured in the tavern on the M1 Pro (18 lamps, 960 probes): 0.1 ms of GPU, about a second when the scene starts, half
of it loading textures the picture needs anyway. With 18 lamps spread over the hall the bounced light varies about 3.5
times from the darkest corner to the brightest wall: hard to see at a `Bounce` of 0.15, so the hall uses 0.3.

### Open rooms

A room normally keeps its lamps' light to itself (`RoomUtils.h`). With `RoomComponent::Open` it does not: its lamps light whatever they reach, held
back by shadows only (give them `CastShadows`), and all open rooms with a `Bounce` are traced together, so that light goes out through doorways and
comes back off the next room's walls. Differences from the above: probes 1 m apart, four bounces instead of two, and the amounts are the ones traced,
not scaled to `RoomBox::Fill`, since the light no longer stays in one box. A lamp in an open room does not light closed ones. Off by default;
the duel's map uses it (docs/Multiplayer.md): 9 rooms, 4455 probes and 12 lamps take 0.5 to 0.9 s at the start (M1 Pro, release).

A door that opens lets light through. `BounceLight::AddState` (Lua `bounce.add_state`) traces again, with the door where it stands now, only what passes
near it, and keeps the difference from the first trace; `SetState` blends it in by how far the door is open, without tracing anything. States add up,
so light that needs two doors open at once, one behind the other, is left out. A scene that never asks for a state is traced as before.

## Wet surfaces

A scene after rain: `EnvironmentComponent::Wetness` (0 dry .. 1 soaked) and `PuddleLevel` (0..1). In `GetSurface`
(`shaders/Mesh.hlsl`, `ApplyWetness`) every static surface (not skinned characters, as for decals: the draw's
`Weathered` flag) darkens as water fills its pores, down to `WetAlbedoFloor` (0.6) of its albedo when soaked, and its
roughness falls towards 0.22, fully on what faces up and half as much on walls. Puddles stand on upward faces where
the relief (the height map, the metallic/roughness texture's red channel, as for parallax) lies below
`PuddleLevel x Wetness`: roughness 0.1 (not a perfect mirror, so a lamp, a point, keeps a glint a few pixels wide) and
the normal map flattened to the water's face. A material without the height map has no hollows and no puddles.

The darkening is shared with the guards (`Scene/WetnessUtils.h`, `WetAlbedo`; `MarkedAlbedo`): a thief against wet
stone is judged against the stone as drawn. The gloss is the picture's only, as perception lights every surface as
matte. A few instructions per pixel: no measurable cost. The street (`Scenes/Street.pscene`) is wet at 0.85, puddles
at 0.35.

One floor can be wet in a dry scene: a decal's `Puddles` (`DecalComponent`) stands water at that level in the hollows
inside its box, the same way (`StandWater`), and nothing else about the surface changes (the picture's only). The crypt's
joints give its candles back by it.

## A small flame, a place's own look

A point light's `SourceRadius` (metres, default 1) is the `r` of the falloff `window² / (d² + r²)`
(`Scene/LightUtils.h`, `shaders/Lighting.hlsli`). At 1 the light levels off within a metre of the lamp; a candle's 0.35
keeps climbing to the flame, eight times as bright beside it, and is within 6% of the same light four metres off. The
guards, the fog, the contact shadows and the bounced light use the same `r`.

`LookVolumeComponent` (`Scene/LookUtils.h`) gives one place its own contrast, saturation, vignette, bloom and ambient
occlusion while the camera is in its box, fading in from its sides: a scene has one `Environment`, and the crypt under the
manor should not look like its garden. Chosen once a frame on the CPU: it costs nothing by itself.

## Per-copy variation

`MeshComponent::Variation` (0..1): copies of one prop differ a little by where they stand. The renderer seeds each
copy from its world origin rounded to the centimetre (`Scene/VariationUtils.h`, `VariationAt`): a shade (the albedo
times 1 +- up to 0.22) and a warmth (red up and blue down, or the reverse, by up to 0.08), carried in the instance's
constants (`DrawConstants::Variation`), so copies stay one instanced draw. `GetSurface` (`shaders/Mesh.hlsl`) tints the
albedo by `VariationTint` and makes a darker (grimier) copy a little rougher. Perception reads the tint's luminance
(`VariationAlbedo`) on the copy's albedo: a thief against a dark crate is judged against the crate as drawn. The
roughness is the picture's only. Skinned meshes are never varied. No measurable cost. `Tools/BuildDemoProject.py`
gives each prop family its amount (`PROP_VARIATION`: crates, sacks and pottery 1, furniture 0.5-0.8, the building's
own pieces, doors and what glows none); the prop lab shows the props as made.

Tests: `RendererTests.cpp` ("Wet after rain: static surfaces darken ... puddles only in hollows").
