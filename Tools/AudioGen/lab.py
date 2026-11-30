#!/usr/bin/env python3
"""Copies AudioGen series into the audio lab, to hear candidates in the game before judging them (docs/AudioLab.md).

    python3 Tools/AudioGen/lab.py compare_medium fourth    # these series (their finished clips that passed the checks)
    python3 Tools/AudioGen/lab.py --clear                   # empty the lab's candidates

The clips go to DemoProject/Assets/Audio/Lab/<series>/ (git-ignored: candidates never enter the repository this way;
promote.py does that for accepted ones) and DemoProject/Assets/Audio/Lab/candidates.lua lists every series there,
grouped by sound, for the lab's "Kandydaci" tab. Reload Scenes/AudioLab.pscene afterwards. Standard library only.
"""

import argparse
import json
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE / "out"
LAB = HERE.parent.parent / "DemoProject" / "Assets" / "Audio" / "Lab"


def copy_series(name, out=OUT, lab=LAB):
    """Copies one series' finished clips that passed the checks; returns how many."""
    index = out / name / "series.json"
    if not index.is_file():
        raise FileNotFoundError(f"no series {name} in {out}")
    clips = json.loads(index.read_text(encoding="utf-8")).get("clips", [])
    target = lab / name
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    count = 0
    for clip in clips:
        source = out / name / clip["file"]
        if clip.get("checks", {}).get("passed") and source.is_file():
            shutil.copy2(source, target / clip["file"])
            count += 1
    return count


def write_index(lab=LAB):
    """candidates.lua: every series in the lab, one group per series and sound."""
    groups = []
    for series in sorted(p for p in lab.iterdir() if p.is_dir()) if lab.is_dir() else []:
        by_sound = {}
        for wav in sorted(series.glob("*.wav")):
            by_sound.setdefault(wav.stem.rsplit("_", 1)[0], []).append(f"Audio/Lab/{series.name}/{wav.name}")
        for sound, clips in by_sound.items():
            groups.append((f"{series.name} / {sound}", clips))
    lines = ["-- Written by Tools/AudioGen/lab.py (git-ignored): AudioGen candidates for the audio lab's Kandydaci tab.",
             "return {"]
    for name, clips in groups:
        lines.append(f'    {{ name = {json.dumps(name)}, clips = {{ {", ".join(json.dumps(c) for c in clips)} }} }},')
    lines.append("}")
    lab.mkdir(parents=True, exist_ok=True)
    (lab / "candidates.lua").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("series", nargs="*", help="series under Tools/AudioGen/out")
    parser.add_argument("--clear", action="store_true", help="remove every candidate from the lab")
    args = parser.parse_args()
    if args.clear and LAB.exists():
        shutil.rmtree(LAB)
    for name in args.series:
        try:
            print(f"{name}: {copy_series(name)} clip(s)")
        except FileNotFoundError as error:
            sys.exit(str(error))
    groups = write_index()
    print(f"{len(groups)} group(s) in {LAB / 'candidates.lua'}; reload Scenes/AudioLab.pscene")


if __name__ == "__main__":
    main()
