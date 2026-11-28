#!/usr/bin/env python3
"""Writes the engine commands that render one thumbnail per prop (for the asset library, Tools/AssetLibrary).

    python3 Tools/PropGen/thumbnails.py          # writes docs/art/props/Thumbnails.jsonl
    PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl --project DemoProject

Each prop is shot where it stands in Scenes/PropLab.pscene, from the front and a little above, framed by its
bounds from its provenance, under a brighter studio light and without fog (set through script.exec), into
docs/art/props/thumbs/<prop>.png (256 x 256). Run after generate.py and Tools/BuildDemoProject.py.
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


def placements():
    """{prop stem: (position, yaw)} for every prop in the prop lab, by its mesh path."""
    scene = json.loads((ASSETS / "Scenes" / "PropLab.pscene").read_text(encoding="utf-8"))
    found = {}
    for entity in scene["Entities"]:
        mesh = entity["Components"].get("Mesh", {}).get("Mesh", "")
        if mesh.startswith("Models/Props/") and mesh.endswith(".glb"):
            stem = Path(mesh).stem
            transform = entity["Components"]["Transform"]
            found.setdefault(stem, (transform["Translation"], transform["Rotation"][1]))
    return found


def camera_for(position, yaw, bounds):
    low, high = bounds["min"], bounds["max"]
    size = max(high[i] - low[i] for i in range(3))
    centre = [(low[i] + high[i]) / 2 for i in range(3)]
    # The prop's front is -Z in its own space (chairs, doors); turn that by its yaw.
    distance = size / 2 / math.tan(math.radians(FOV / 2)) * 1.25 + 0.3
    angle = math.radians(yaw)
    front = (-math.sin(angle), 0.0, -math.cos(angle))
    target = [position[0] + centre[0], position[1] + centre[1], position[2] + centre[2]]
    eye = [target[0] + front[0] * distance * 0.85 + distance * 0.35, target[1] + distance * 0.45,
           target[2] + front[2] * distance * 0.85]
    return {"position": [round(v, 3) for v in eye], "target": [round(v, 3) for v in target], "fov": FOV}


def main():
    lines = ["# Prop thumbnails for the asset library (Tools/PropGen/thumbnails.py writes this file; do not edit).",
             "# PenumbraEditor --headless --exec docs/art/props/Thumbnails.jsonl --project DemoProject",
             json.dumps({"cmd": "scene.open", "path": "Scenes/PropLab.pscene"}),
             json.dumps({"cmd": "play"}),
             json.dumps({"cmd": "script.exec", "code": STUDIO}),
             json.dumps({"cmd": "simulate", "seconds": 0.3})]
    where = placements()
    count = 0
    for meta in sorted((ASSETS / "Models" / "Props").glob("*/*.json")):
        provenance = json.loads(meta.read_text(encoding="utf-8"))
        if meta.stem not in where:
            print(f"skipped {meta.stem}: not in the prop lab")
            continue
        position, yaw = where[meta.stem]
        lines.append(json.dumps({"cmd": "render.screenshot", "path": f"docs/art/props/thumbs/{meta.stem}.png",
                                 "width": SIZE, "height": SIZE, "camera": camera_for(position, yaw, provenance["bounds"])}))
        count += 1
    (OUT / "thumbs").mkdir(parents=True, exist_ok=True)
    (OUT / "Thumbnails.jsonl").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{count} thumbnails: {OUT / 'Thumbnails.jsonl'}")


if __name__ == "__main__":
    main()
