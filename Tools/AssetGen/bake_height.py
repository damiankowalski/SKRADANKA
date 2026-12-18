"""Writes the height (the red channel of <name>_mr.png, read by the engine's parallax occlusion mapping,
MaterialComponent::Parallax) into materials made before AssetGen stored it, from their albedo exactly as generate.py
does. Changes only the red channel and the provenance's map note; running it twice changes nothing.

    .venv/bin/python bake_height.py                      # every AssetGen material in DemoProject/Assets/Textures
    .venv/bin/python bake_height.py ../../DemoProject/Assets/Textures/StoneWall/stone_wall_1000.json
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from assetgen import processing as proc

ROOT = Path(__file__).resolve().parents[2]
TEXTURES = ROOT / "DemoProject" / "Assets" / "Textures"
NOTE = "glTF: G roughness, B metallic; R height (parallax)"


def load(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float32) / 255.0


def bake(record_path: Path) -> bool:
    record = json.loads(record_path.read_text(encoding="utf-8"))
    if record.get("tool") != "Penumbra AssetGen":
        return False
    name = record_path.stem
    albedo_path, mr_path = record_path.with_name(f"{name}_albedo.png"), record_path.with_name(f"{name}_mr.png")
    if not albedo_path.is_file() or not mr_path.is_file():
        return False
    height = proc.height_from_albedo(load(albedo_path))
    mr = np.asarray(Image.open(mr_path).convert("RGB")).copy()
    red = (np.clip(height, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    if mr.shape[:2] != red.shape:
        red = np.asarray(Image.fromarray(red).resize((mr.shape[1], mr.shape[0]), Image.LANCZOS))
    changed = not np.array_equal(mr[..., 0], red)
    if changed:
        mr[..., 0] = red
        Image.fromarray(mr).save(mr_path, optimize=True)
    maps = record.setdefault("maps", {})
    if maps.get("metallic_roughness") != NOTE:
        maps["metallic_roughness"] = NOTE
        record_path.write_text(json.dumps(record, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        changed = True
    return changed


def main(args: list[str]) -> int:
    records = [Path(a).resolve() for a in args] or sorted(TEXTURES.glob("*/*.json"))
    baked = [r for r in records if bake(r)]
    for record in baked:
        print("baked", record.relative_to(ROOT))
    print(f"{len(baked)} of {len(records)} files changed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
