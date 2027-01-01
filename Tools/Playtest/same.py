#!/usr/bin/env python3
"""Does the game for one still play exactly as it did? The same recorded input is played with today's scripts and with those
of another commit, and every frame is compared: where the thief and the camera are and look, every clip, sound, noise and
piece of the HUD the scripts ask for. For taking code out of a script to share it (docs/Multiplayer.md, "Shared code").

    python3 Tools/Playtest/same.py --against origin/main            # exit 0: not one difference
    python3 Tools/Playtest/same.py --against HEAD~1 --run jumps

Only DemoProject/Assets/Scripts is taken from the other commit; scenes, assets and the engine are today's in both.
"""

import argparse
import io
import json
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Every call out of the scripts, with its arguments to the last digit, and the thief and the camera after each of his frames.
HOOK = r"""
local function show(v, depth)
    local t = type(v)
    if t == 'number' then return string.format('%.17g', v) end
    if t == 'string' or t == 'boolean' or t == 'nil' then return tostring(v) end
    if t == 'table' then
        if (depth or 0) > 3 then return '...' end
        local keys, parts = {}, {}
        for k in pairs(v) do keys[#keys + 1] = k end
        table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)
        for _, k in ipairs(keys) do parts[#parts + 1] = tostring(k) .. '=' .. show(v[k], (depth or 0) + 1) end
        return '{' .. table.concat(parts, ',') .. '}'
    end
    local ok, x = pcall(function() return v.x end)
    if ok and type(x) == 'number' then return string.format('(%.17g %.17g %.17g)', v.x, v.y, v.z) end
    local named, name = pcall(function() return v:get_name() end)
    return named and '<' .. tostring(name) .. '>' or t
end
local calls, frame = {}, 0
local function wrap(owner, label, names)
    for _, name in ipairs(names) do
        local real = owner[name]
        owner[name] = function(...)
            local parts = {}
            for i = 1, select('#', ...) do parts[i] = show((select(i, ...))) end
            calls[#calls + 1] = label .. '.' .. name .. '(' .. table.concat(parts, ', ') .. ')'
            return real(...)
        end
    end
end
wrap(ui, 'ui', { 'text', 'rect', 'image' })
wrap(anim, 'anim', { 'play', 'set_speed', 'set_layer', 'clear_layer' })
wrap(audio, 'audio', { 'play_at' })
wrap(ai, 'ai', { 'emit_noise', 'notify', 'knock_out' })
wrap(character, 'character', { 'move', 'jump' })
wrap(stim, 'stim', { 'set_lights' })
local player = scene.find('Player')
local thief, camera = player:script(), scene.find('Camera')
local doors = {}
for _, e in ipairs(scene.entities_with('Script')) do
    local script = e:script()
    if script and script.is_door then doors[#doors + 1] = e end
end
local update = thief.on_update
thief.on_update = function(self, dt)
    update(self, dt)
    frame = frame + 1
    local model = self.model
    playtest.record({ frame = frame, thief = show(player:get_position()) .. show(player:forward()),
        model = model and show(model:forward()) .. show(model:up()) or '', camera = show(camera:get_position()) .. show(camera:forward()),
        lean = player:has('FogOfWar') and show(player:get('FogOfWar').Lean) or '',
        shape = player:has('PerceptionTarget') and show(player:get('PerceptionTarget').SilhouettePoints) or '',
        height = player:has('CharacterController') and show(player:get('CharacterController').Height) or '', calls = calls,
        doors = (function() local all = {} for i, door in ipairs(doors) do all[i] = show(door:forward()) end return table.concat(all, ' ') end)() })
    calls = {}
end
return true
"""


def keys(*steps):
    """("W+LeftShift", 1.5) holds, "Space" presses, 0.5 waits, (x, y) moves the mouse."""
    out = []
    for step in steps:
        if isinstance(step, str):
            out.append({"press": step})
        elif isinstance(step, (int, float)):
            out.append({"wait": step})
        elif isinstance(step[0], str):
            out.append({"hold": step[0], "seconds": step[1]})
        else:
            out.append({"move": list(step)})
    return out


# At the cellar's lock: the picking begun; the right letter pressed (of `n`, one after the other).
AT_LOCK = """local p = scene.find('Player') p:set_position(vec3(-10.25, 0.1, -12.9)) return true"""
PICK = """local p = scene.find('Player') lock = scene.find('CellarDoor'):script() lock:on_use(p) return lock.picking ~= nil"""
RIGHT = "local k = lock.picking k:press(k:current()) return true"
WRONG = "local k = lock.picking k:press(k:current() == 'W' and 'A' or 'W') return true"


def lua(code):
    return [{"expect": code, "message": "at the lock"}]


# name: (scene, game values, steps, the most frames)
RUNS = {
    "moves": ("Scenes/Stealth.pscene", "", keys(
        0.5, (800, 450), ("W", 1.0), (1100, 420), ("W+LeftShift", 1.5), ("W+A+LeftShift+LeftAlt", 1.0), (500, 500), ("D", 1.0), "C", 0.3, ("Q", 0.6),
        0.4, ("E", 0.6), 0.4, ("W", 1.2), "C", 0.5, ("Q", 0.5), ("E", 0.8), ("Q+W", 0.5), (900, 200), ("S", 1.5), (300, 700), ("S+D", 1.5),
        ("S+LeftShift", 2.0), 0.5, (1500, 450), ("A+LeftShift", 2.5), ("E", 1.0), 0.5), 3000),
    "jumps": ("Scenes/Stealth.pscene", "", keys(
        0.5, (800, 450), "Space", 1.2, ("W+Space", 1.0), ("W+LeftShift", 0.4), "Space", ("W+LeftShift", 1.2), "C", 0.3, "Space", 1.0, "C", 0.2,
        ("W+LeftShift+LeftAlt+Space", 2.0), ("Q+Space", 0.6), 1.0), 2000),
    "hands": ("Scenes/Stealth.pscene", "", keys(
        0.5, (800, 450), "V", 0.7, ("MouseRight", 0.5), "MouseRight+MouseLeft", 3.0, "2", ("MouseRight+W", 1.0), "MouseRight+MouseLeft", 0.3, "Space",
        2.0, "F1", "F", 0.5, ("W+LeftShift", 2.0), "F", 0.5, "G", 1.0), 2400),
    "locks": ("Scenes/Stealth.pscene", "", keys(0.3) + lua(AT_LOCK) + keys(0.5) + lua(PICK) + keys(0.3, "W", 0.2, "A", 0.2, "S", 0.2, "D", 0.2, (1100, 420), 0.4)
              + (lua(RIGHT) + keys(0.2)) * 2 + lua(WRONG) + keys(0.2, (200, 500), 0.4, "F", 0.5) + lua(PICK) + (keys(0.2) + lua(RIGHT)) * 6
              + keys(1.5, ("W", 1.0)), 2400),
    "route": ("Scenes/Stealth.pscene", "playtest=Playtest/Stealth/DarkHall", [{"wait": 170}], 12000),
    "doors": ("Scenes/MayorsManor.pscene", "playtest=Playtest/MayorsManor/BackStairs", [{"wait": 100}], 6000),
}


def project_of(commit: str, out: Path) -> Path:
    """Today's project with that commit's scripts. The copy shares its blocks with the original (cp -c) where it can."""
    project = out / "project"
    if project.exists():
        shutil.rmtree(project)
    if subprocess.run(["cp", "-cR", str(ROOT / "DemoProject"), str(project)], capture_output=True).returncode != 0:
        shutil.copytree(ROOT / "DemoProject", project)
    shutil.rmtree(project / "Assets/Scripts")
    data = subprocess.run(["git", "archive", commit, "DemoProject/Assets/Scripts"], cwd=ROOT, capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        archive.extractall(out / "scripts", filter="data")
    shutil.move(str(out / "scripts/DemoProject/Assets/Scripts"), str(project / "Assets/Scripts"))
    shutil.rmtree(out / "scripts")
    return project


def play(runtime: Path, project: Path, name: str, out: Path) -> list[str]:
    scene, values, steps, frames = RUNS[name]
    out.mkdir(parents=True, exist_ok=True)
    drive, trace = out / f"{name}.drive.jsonl", out / f"{name}.jsonl"
    trace.unlink(missing_ok=True)
    drive.write_text("\n".join(json.dumps(step) for step in [{"expect": HOOK, "message": "watching"}] + steps) + "\n")
    command = [str(runtime), "--project", str(project), "--scene", scene, "--headless", "--no-render", "--fixed-timestep", "0.0166666667",
               "--seed", "7", "--frames", str(frames), "--drive", str(drive), "--playtest-out", str(trace)]
    if values:
        command += ["--set", values]
    with open(out / f"{name}.log", "w") as log:
        subprocess.run(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, timeout=600)
    return [line for line in trace.read_text().splitlines() if '"frame"' in line] if trace.exists() else []


def difference(before: list[str], after: list[str]) -> str | None:
    for a, b in zip(before, after):
        if a != b:
            a, b = json.loads(a), json.loads(b)
            for key in a:
                if a[key] != b.get(key):
                    if key == "calls":
                        pairs = [(x, y) for x, y in zip(a[key], b[key]) if x != y] or [(len(a[key]), len(b[key]))]
                        return f"frame {a['frame']}: {pairs[0][0]} became {pairs[0][1]}"
                    return f"frame {a['frame']}: {key} {a[key]} became {b.get(key)}"
    return None if len(before) == len(after) else f"{len(before)} frames became {len(after)}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--against", default="origin/main", help="the commit whose scripts are the measure")
    parser.add_argument("--run", action="append", choices=RUNS, help="only this one (may be given again)")
    parser.add_argument("--runtime", type=Path, default=ROOT / "build/release/bin/PenumbraRuntime")
    parser.add_argument("--out", type=Path, default=ROOT / "out/same")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    old = project_of(args.against, args.out)
    failed = False
    for name in args.run or RUNS:
        before = play(args.runtime, old, name, args.out / "before")
        after = play(args.runtime, ROOT / "DemoProject", name, args.out / "after")
        found = difference(before, after) if len(before) > 60 else f"only {len(before)} frames were recorded: see {args.out / 'before'}"
        calls = sum(len(json.loads(line)["calls"]) for line in after)
        print(f"{'DIFFERENT' if found else 'the same'}  {name}: {len(after)} frames, {calls} calls{': ' + found if found else ''}", flush=True)
        failed = failed or found is not None
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
