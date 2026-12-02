#!/usr/bin/env python3
"""Writes the engine commands that render one thumbnail per prop (for the asset library, Tools/AssetLibrary).

    python3 Tools/PropGen/thumbnails.py          # writes docs/art/props/Thumbnails.jsonl
    PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl --project DemoProject

Each prop is shot on its own in a studio the commands set up far from the prop lab (a stone floor, a key and a
fill light scaled to the prop, no fog), from the front and a little above, framed by its bounds from its
provenance, into docs/art/props/thumbs/<prop>.png (256 x 256): nothing of the lab stands in front of a wall or a
beam. Run after generate.py; the prop lab scene only gives the night sky and the materials' setting.
"""

import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
ASSETS = REPO / "DemoProject" / "Assets"
OUT = REPO / "docs" / "art" / "props"
SIZE = 256
FOV = 40.0

STUDIO = ("local e = scene.find('Environment'); "
          "e:set('Environment', {AmbientColor = {0.22, 0.21, 0.2}, FogDensity = 0.0, EnvironmentIntensity = 0.6}); "
          "return true")


STUDIO_AT = (200.0, 0.0, 200.0)
FLOOR = {"Transform": {"Translation": [STUDIO_AT[0], -0.5, STUDIO_AT[2]], "Scale": [200, 1, 200]},
         "Mesh": {"Mesh": "builtin:cube"},
         "Material": {"AlbedoTexture": "Textures/StoneFloor/stone_floor_1000_albedo.png",
                      "NormalTexture": "Textures/StoneFloor/stone_floor_1000_normal.png",
                      "MetallicRoughnessTexture": "Textures/StoneFloor/stone_floor_1000_mr.png", "UVScale": [100.0, 100.0]}}


def camera_for(bounds):
    """The camera, a key light and a fill light for a prop standing at the studio's mark, facing -Z."""
    low, high = bounds["min"], bounds["max"]
    size = max(high[i] - low[i] for i in range(3))
    centre = [(low[i] + high[i]) / 2 for i in range(3)]
    distance = size / 2 / math.tan(math.radians(FOV / 2)) * 1.25 + 0.3
    target = [STUDIO_AT[i] + centre[i] for i in range(3)]
    eye = [target[0] + distance * 0.35, target[1] + distance * 0.45, target[2] - distance * 0.85]
    camera = {"position": [round(v, 3) for v in eye], "target": [round(v, 3) for v in target], "fov": FOV}

    def light(offset, strength):
        # Point lights fade as 1 / (d^2 + 1) (Scene/LightUtils.h): scale the intensity so a prop of any size gets the
        # same light.
        reach = math.sqrt(sum(o * o for o in offset))
        return {"Transform": {"Translation": [round(target[i] + offset[i], 3) for i in range(3)]},
                "PointLight": {"Intensity": round(strength * (reach * reach + 1.0), 3), "Range": round(reach * 3.0, 3)}}

    key = light((-distance * 0.6, distance * 0.9, -distance * 0.7), 2.2)
    fill = light((distance * 0.9, distance * 0.3, -distance * 0.5), 0.6)
    return camera, key, fill


def main():
    lines = ["# Prop thumbnails for the asset library (Tools/PropGen/thumbnails.py writes this file; do not edit).",
             "# PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl --project DemoProject",
             json.dumps({"cmd": "scene.open", "path": "Scenes/PropLab.pscene"}),
             json.dumps({"cmd": "play"}),
             json.dumps({"cmd": "script.exec", "code": STUDIO}),
             json.dumps({"cmd": "entity.create", "name": "StudioFloor", "components": FLOOR}),
             json.dumps({"cmd": "entity.create", "name": "StudioKey", "components": {
                 "PointLight": {"Color": [1.0, 0.9, 0.78], "CastShadows": True}}}),
             json.dumps({"cmd": "entity.create", "name": "StudioFill", "components": {
                 "PointLight": {"Color": [0.75, 0.82, 1.0], "CastShadows": False}}})]
    count = 0
    for meta in sorted((ASSETS / "Models" / "Props").glob("*/*.json")):
        provenance = json.loads(meta.read_text(encoding="utf-8"))
        mesh = f"Models/Props/{meta.parent.name}/{provenance['files']['lod0']}"
        # A held prop's pivot is its grip: stand it on the floor by its lowest point (a lantern hangs below its bail).
        lift = -provenance["bounds"]["min"][1] if provenance.get("pivot") == "grip" else 0.0
        bounds = {key: [v + (lift if i == 1 else 0.0) for i, v in enumerate(provenance["bounds"][key])] for key in ("min", "max")}
        camera, key, fill = camera_for(bounds)
        at = [STUDIO_AT[0], round(STUDIO_AT[1] + lift, 4), STUDIO_AT[2]]
        lines += [json.dumps({"cmd": "entity.set", "name": "StudioKey", "components": key}),
                  json.dumps({"cmd": "entity.set", "name": "StudioFill", "components": fill}),
                  json.dumps({"cmd": "entity.create", "name": "StudioProp", "components": {
                      "Transform": {"Translation": at}, "Mesh": {"Mesh": mesh, "CastShadows": True}}}),
                  json.dumps({"cmd": "simulate", "frames": 2}),
                  json.dumps({"cmd": "render.screenshot", "path": f"docs/art/props/thumbs/{meta.stem}.png",
                              "width": SIZE, "height": SIZE, "camera": camera}),
                  json.dumps({"cmd": "entity.destroy", "name": "StudioProp"})]
        count += 1
    (OUT / "thumbs").mkdir(parents=True, exist_ok=True)
    (OUT / "Thumbnails.jsonl").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{count} thumbnails: {OUT / 'Thumbnails.jsonl'}")


if __name__ == "__main__":
    main()
