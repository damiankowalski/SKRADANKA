---
name: penumbra-generate-picture
description: Make pictures for the game that do not tile (paintings, portraits, tapestries, signs, paper for readables, concept art, loading screens, item icons) with ArtStudio, the studio the owner also uses on a local page (Z-Image Turbo and FLUX.2 klein through mflux on the owner's Mac). Use when asked for such a picture, to edit one from the owner's gallery, or to save one into the game.
---

# Make a picture with ArtStudio

The tool, the models and the rules: `Tools/ArtStudio/README.md`. What the world looks like: `docs/art/World.md`.
Tileable materials (walls, floors) are AssetGen's (`penumbra-generate-texture`), not this.

## When

* A picture the game needs, or a candidate for the owner to judge. The owner approved agents generating here
  (2026-12-06); saving a picture as final (into `DemoProject`) only when the owner chose it.
* Only on the owner's Apple Silicon Mac. Never install or download anything for it: if `studio.py` reports a missing
  model or mflux, tell the owner.

## How

```sh
P=Tools/AssetGen/.venv/bin/python
$P Tools/ArtStudio/studio.py kinds                                     # the kinds, their sizes
$P Tools/ArtStudio/studio.py generate --kind painting --pl "..." --variants 4
$P Tools/ArtStudio/studio.py edit <id> --pl "co zmienić" --variants 2   # change only that, keep the rest
$P Tools/ArtStudio/studio.py variation <id> --strength 0.5             # the same composition, other details
$P Tools/ArtStudio/studio.py final <id> <name>                         # into DemoProject/Assets/Textures/Pictures
```

1. Describe the picture plainly (Polish with `--pl`, or English with `--en`): subject, place, light, materials.
   The kind adds the world's style. Never name games, films, studios or living artists.
2. Read each printed file to look at it. Fix by editing the best one (`edit`) rather than regenerating: what is good
   stays. Several small edits beat one long instruction.
3. Show the owner the candidates (they are in the page's gallery too, at http://127.0.0.1:8770 when the studio runs).
   Faces in portraits and lettering on signs are where the models fail most: look closely and say so.
4. One run at a time; a run waits while the page's job holds the model. A series of 4 takes several minutes: run it
   in the background.
5. Final pictures are committed with their `.json` provenance; the gallery (`~/AI/pracownia`) never is.
