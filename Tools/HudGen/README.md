# HudGen

Pictures for the screen, drawn in Blender from a script. No outside models, textures or photographs: all our own work.

| Script | Draws | Used by |
|---|---|---|
| `light_gauge.py` | `Assets/Hud/LightGauge.png` (16 pictures of the duel's light gauge, from out to white-hot, 4 a row) and `LightGaugeGlow.png` (the light round its case) | `Scripts/LightGem.lua` (`BRIGHT`), docs/Multiplayer.md |

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python Tools/HudGen/light_gauge.py
```

About two minutes. A test in `PenumbraTests` (Net) checks that every picture is brighter than the one before, the case's corners included.
