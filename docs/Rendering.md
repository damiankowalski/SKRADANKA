# Rendering notes

How the renderer treats what it is given, where that is not obvious from the components (`docs/Components.md`).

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
shimmer of thin detail from frame to frame (temporal anti-aliasing, still on the Roadmap). About 0.12 ms at 1600 x 900
on the Mac. `SceneRendererSettings::EdgeSmoothing`, `--debug-ui noedgesmooth` to compare.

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

Tests: `RendererTests.cpp` ("Wet after rain: static surfaces darken ... puddles only in hollows").
