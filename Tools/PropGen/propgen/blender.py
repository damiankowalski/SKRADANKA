"""Runs a Blender family (ENGINE = "blender") through Blender without a window and turns what it built into Props
(Tools/PropGen/README.md, "Blender"). Python's standard library only; Blender itself runs propgen/blender_kit.py.

Blender is looked for in $BLENDER, then in the application's usual place on macOS and Windows (4.5 LTS, the version
Tools/ImportCharacters.py uses). Without it a Blender family cannot be regenerated, but its committed files are still
checked (generate.py --check, the tests).
"""

import json
import os
import shutil
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from .mesh import Face, Part, Prop

KIT = Path(__file__).resolve().parent / "blender_kit.py"
PLACES = ["/Applications/Blender.app/Contents/MacOS/Blender",
          r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe"]


def find():
    """The Blender executable, or None."""
    for candidate in [os.environ.get("BLENDER")] + PLACES + [shutil.which("blender")]:
        if candidate and Path(candidate).is_file():
            return candidate
    return None


def version(executable):
    """Blender's version line, e.g. "Blender 4.5.17 LTS"."""
    output = subprocess.run([executable, "--version"], capture_output=True, text=True, check=True).stdout
    return next((line.strip() for line in output.splitlines() if line.startswith("Blender")), "Blender")


def build_family(module, materials, executable):
    """{variant: Prop} for every variant of a Blender family, in one Blender run."""
    with tempfile.TemporaryDirectory() as folder:
        request, result = Path(folder) / "request.json", Path(folder) / "result.json"
        request.write_text(json.dumps({"materials": materials, "variants": module.VARIANTS}), encoding="utf-8")
        command = [executable, "--background", "--factory-startup", "--python-exit-code", "1", "--python", str(KIT),
                   "--", str(Path(module.__file__).resolve()), str(request), str(result)]
        run = subprocess.run(command, capture_output=True, text=True)
        if run.returncode != 0 or not result.is_file():
            raise RuntimeError(f"Blender failed on {module.FAMILY} ({run.returncode}):\n{run.stdout[-3000:]}\n{run.stderr[-3000:]}")
        built = json.loads(result.read_text(encoding="utf-8"))
    return {variant: to_prop(built[variant], materials) for variant in module.VARIANTS}


def build_families(modules, materials, executable, at_once=3):
    """{family: {variant: Prop}}, a few Blenders side by side."""
    with ThreadPoolExecutor(max_workers=at_once) as pool:
        built = pool.map(lambda module: build_family(module, materials, executable), modules)
        return {module.FAMILY: props for module, props in zip(modules, built)}


def to_prop(built, materials):
    prop = Prop(materials, 0)
    for spec in built["parts"]:
        part = Part(spec["material"], spec["lods"], spec["name"])
        for face in spec["faces"]:
            part.faces.append(Face([tuple(p) for p in face["points"]], tuple(face["normal"]),
                                   [tuple(t) for t in face["uvs"]],
                                   [tuple(n) for n in face["normals"]] if "normals" in face else None))
        prop.parts.append(part)
    for centre, half in built["collision"]:
        prop.collide(centre, half)
    return prop
