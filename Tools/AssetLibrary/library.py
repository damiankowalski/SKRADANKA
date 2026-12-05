#!/usr/bin/env python3
"""The asset library: every texture, prop, sound and model of the project in one list, with the owner's decision on
each (Tools/AssetLibrary/README.md). Python's standard library only.

    python3 Tools/AssetLibrary/library.py serve                    # the page: http://127.0.0.1:8770
    python3 Tools/AssetLibrary/library.py list --kind prop --status accepted --search wood
    python3 Tools/AssetLibrary/library.py list --json              # everything, for an agent
    python3 Tools/AssetLibrary/library.py set prop:crate_small accepted --note "the kitchen yard"

Assets are found where the tools put them; nothing is copied. Decisions (accepted, change, archived, candidate, with
a note) live in docs/assets/decisions.json, in the repository, so every agent and the owner's planning project see
them. A sound candidate's decision also goes to its series' feedback.json, so Tools/AudioGen/promote.py carries it
out as before.
"""

import argparse
import datetime
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
ASSETS = REPO / "DemoProject" / "Assets"
DECISIONS = REPO / "docs" / "assets" / "decisions.json"
AUDIOGEN_OUT = REPO / "Tools" / "AudioGen" / "out"
CAST = REPO / "docs" / "art" / "characters" / "cast.json"
VIEW_ORDER = ("front", "three_quarter", "side", "back")

KINDS = ("texture", "prop", "sound", "model", "character")
STATUSES = ("candidate", "accepted", "change", "archived")
# A sound candidate's decision as the listening room writes it (Tools/AudioGen/review.py).
TO_FEEDBACK = {"accepted": "accept", "change": "change", "archived": "reject", "candidate": None}
FROM_FEEDBACK = {"accept": "accepted", "change": "change", "reject": "archived"}


def rel(path):
    """A path relative to the repository (what the page asks the server for); absolute when outside it."""
    resolved = Path(path).resolve()
    try:
        return resolved.relative_to(REPO.resolve()).as_posix()
    except ValueError:
        return resolved.as_posix()


def read_json(path):
    try:
        return json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None


# ------------------------------------------------------------------------------------------------ where assets are used

def usage_index(assets=ASSETS):
    """{asset path relative to Assets: [scene or script names using it]} from every scene, prefab and script."""
    used = {}
    pattern = re.compile(r'"((?:Textures|Models|Audio)/[^"]+)"')
    for path in sorted(list(assets.rglob("*.pscene")) + list(assets.rglob("*.pprefab")) + list(assets.rglob("*.lua"))):
        try:
            text = path.read_text(encoding="utf-8")
        except OSError:
            continue
        for found in set(pattern.findall(text)):
            used.setdefault(found, []).append(path.relative_to(assets).as_posix())
    return used


def used_by(used, *paths):
    users = set()
    for path in paths:
        users.update(used.get(path, []))
    return sorted(users)


# ------------------------------------------------------------------------------------------------ the scan

def scan_textures(used, assets=ASSETS):
    found = []
    catalog = REPO / "docs" / "art" / "textures" / "catalog"
    in_game = {meta.stem: meta.parent.relative_to(assets).as_posix() for meta in (assets / "Textures").glob("*/*.json")}
    for meta in sorted(catalog.glob("*/*.json")):
        data = read_json(meta) or {}
        stem = meta.stem
        folder = in_game.get(stem)
        paths = [f"{folder}/{stem}_{m}.png" for m in ("albedo", "normal", "mr")] if folder else []
        found.append({
            "id": f"texture:{stem}", "kind": "texture", "name": stem, "group": data.get("material", meta.parent.name),
            "note": (data.get("catalog") or {}).get("note", ""), "preview": rel(meta.with_suffix(".png")),
            "provenance": rel(meta), "in_game": bool(folder), "location": folder or "",
            "used_in": used_by(used, *paths), "details": {"seed": data.get("seed"), "model": (data.get("model") or {}).get("id")},
            "default_status": "accepted" if folder else "candidate"})
    return found


def scan_props(used, assets=ASSETS):
    found = []
    for meta in sorted((assets / "Models" / "Props").glob("*/*.json")):
        data = read_json(meta) or {}
        thumb = REPO / "docs" / "art" / "props" / "thumbs" / f"{meta.stem}.png"
        mesh = f"Models/Props/{meta.parent.name}/{meta.stem}.glb"
        found.append({
            "id": f"prop:{meta.stem}", "kind": "prop", "name": meta.stem, "group": data.get("family", meta.parent.name),
            "note": ", ".join(f"{k} {v}" for k, v in (data.get("parameters") or {}).items() if not isinstance(v, (list, dict))),
            "preview": rel(thumb) if thumb.is_file() else "", "provenance": rel(meta), "in_game": True, "location": mesh,
            "used_in": [u for u in used_by(used, mesh) if u != "Scenes/PropLab.pscene"],
            "details": {"triangles": data.get("triangles"), "size_m": [round(data["bounds"]["max"][i] - data["bounds"]["min"][i], 2)
                                                                       for i in range(3)] if data.get("bounds") else None},
            "default_status": "candidate"})
    return found


def scan_sounds(used, assets=ASSETS, audiogen_out=AUDIOGEN_OUT):
    found = []
    generated = assets / "Audio" / "Generated"
    for meta in sorted(generated.glob("*.json")):
        data = read_json(meta) or {}
        path = f"Audio/Generated/{meta.stem}.wav"
        found.append({
            "id": f"sound:{meta.stem}", "kind": "sound", "name": meta.stem, "group": data.get("game_name", meta.stem),
            "note": data.get("prompt", ""), "preview": rel(meta.with_suffix(".wav")), "provenance": rel(meta),
            "in_game": True, "location": path, "used_in": used_by(used, path),
            "details": {"seed": data.get("seed"), "owner": (data.get("owner") or {}).get("note", "")},
            "default_status": "accepted"})
    for wav in sorted((assets / "Audio").glob("*.wav")):
        path = f"Audio/{wav.name}"
        found.append({
            "id": f"sound:{wav.stem}", "kind": "sound", "name": wav.stem, "group": "procedural",
            "note": "Procedural placeholder (Tools/BuildDemoProject.py build_audio).", "preview": rel(wav), "provenance": "",
            "in_game": True, "location": path, "used_in": used_by(used, path), "details": {},
            "default_status": "candidate"})
    promoted = {}
    for meta in generated.glob("*.json"):
        source = (read_json(meta) or {}).get("source", {})
        promoted[(source.get("series"), source.get("file"))] = f"Audio/Generated/{meta.stem}.wav"
    # Candidates of AudioGen's series (local only: out/ is not in the repository); one already promoted names its
    # place in the game.
    for index in sorted(audiogen_out.glob("*/series.json")) if audiogen_out.is_dir() else []:
        series = index.parent
        data = read_json(index) or {}
        feedback = (read_json(series / "feedback.json") or {}).get("clips", {})
        for clip in data.get("clips", []):
            stem = clip["file"][:-4]
            verdict = feedback.get(stem, {})
            found.append({
                "id": f"sound-candidate:{series.name}/{stem}", "kind": "sound", "name": stem,
                "group": clip.get("game_name", clip.get("sound", "")), "note": clip.get("prompt", ""),
                "preview": rel(series / clip["file"]), "provenance": rel(index),
                "in_game": (series.name, clip["file"]) in promoted,
                "location": promoted.get((series.name, clip["file"]), f"Tools/AudioGen/out/{series.name}"), "used_in": [],
                "details": {"series": series.name, "checks": "ok" if clip.get("checks", {}).get("passed") else
                            "; ".join(clip.get("checks", {}).get("failures", []))},
                "default_status": FROM_FEEDBACK.get(verdict.get("decision"), "candidate"),
                "feedback_note": verdict.get("note", ""), "series_dir": series.as_posix()})
    return found


def scan_models(used, assets=ASSETS, cast_path=CAST):
    """The character files; each shows the cast made from it (their gallery pictures from the front, one per character)."""
    data = read_json(cast_path) if Path(cast_path).is_file() else None
    found = []
    for glb in sorted((assets / "Models" / "Characters").glob("*.glb")):
        path = f"Models/Characters/{glb.name}"
        views = [{"view": member["id"], "label": member.get("name", member["id"]), "path": member["views"]["front"]}
                 for member in (data or {}).get("cast", []) if member.get("file") == glb.name
                 and "front" in member.get("views", {}) and (REPO / member["views"]["front"]).is_file()]
        found.append({
            "id": f"model:{glb.stem}", "kind": "model", "name": glb.stem, "group": "characters",
            "note": "Quaternius (CC0), DemoProject/Assets/Models/Characters/README.md", "preview": views[0]["path"] if views else "",
            "views": views, "provenance": "", "in_game": True, "location": path, "used_in": used_by(used, path),
            "details": {"characters": ", ".join(v["label"] for v in views) or None}, "default_status": "accepted"})
    return found


def scan_characters(cast_path=CAST):
    """The cast (Tools/BuildDemoProject.py CAST, written to docs/art/characters/cast.json): one card per character with
    its pictures from four sides (Turnarounds.jsonl), what it wears and carries, where it stands and its attributes."""
    data = read_json(cast_path) if Path(cast_path).is_file() else None
    found = []
    for member in (data or {}).get("cast", []):
        views = [{"view": view, "path": member["views"][view]} for view in VIEW_ORDER
                 if view in member.get("views", {}) and (REPO / member["views"][view]).is_file()]
        details = {"file": member.get("file"), "face": member.get("face"), "kit": member.get("kit") or None,
                   "source": member.get("source")}
        details.update(member.get("attributes") or {})
        found.append({
            "id": f"character:{member['id']}", "kind": "character", "name": member.get("name", member["id"]),
            "group": "cast", "note": member.get("role", ""), "preview": views[0]["path"] if views else "",
            "views": views, "provenance": rel(cast_path), "in_game": bool(member.get("used_in")),
            "location": f"Models/Characters/{member.get('file', '')}", "used_in": member.get("used_in", []),
            "wears": member.get("wears", []), "details": details, "default_status": "candidate"})
    return found


def scan(assets=ASSETS, audiogen_out=AUDIOGEN_OUT, decisions_path=DECISIONS, cast_path=CAST):
    """Every asset with its status: the owner's decision where there is one, else the default of its kind."""
    used = usage_index(assets)
    found = scan_textures(used, assets) + scan_props(used, assets) + scan_sounds(used, assets, audiogen_out) + scan_models(used, assets, cast_path)
    found += scan_characters(cast_path)
    decisions = load_decisions(decisions_path)["assets"]
    for asset in found:
        decision = decisions.get(asset["id"])
        asset["status"] = decision["status"] if decision else asset["default_status"]
        asset["decision_note"] = decision.get("note", "") if decision else asset.get("feedback_note", "")
        asset["decided"] = decision.get("date") if decision else None
    return found


# ------------------------------------------------------------------------------------------------ decisions

def load_decisions(path=DECISIONS):
    data = read_json(path) if Path(path).is_file() else None
    if not data or not isinstance(data.get("assets"), dict):
        return {"assets": {}}
    return data


def set_decision(asset_id, status, note="", assets=None, path=DECISIONS):
    """Records the owner's decision on one asset; returns the record. Raises ValueError for an unknown asset or
    status, or a change without a note."""
    if status not in STATUSES:
        raise ValueError(f"status must be one of {', '.join(STATUSES)}")
    note = (note or "").strip()
    if status == "change" and not note:
        raise ValueError("a change needs a note: what should be different")
    assets = assets if assets is not None else scan(decisions_path=path)
    asset = next((a for a in assets if a["id"] == asset_id), None)
    if asset is None:
        raise ValueError(f"no asset {asset_id}")
    data = load_decisions(path)
    record = {"status": status, "note": note, "date": datetime.datetime.now().isoformat(timespec="seconds")}
    data["assets"][asset_id] = record
    data["assets"] = dict(sorted(data["assets"].items()))
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if asset_id.startswith("sound-candidate:"):
        sys.path.insert(0, str(REPO / "Tools" / "AudioGen"))
        import review  # the listening room's own feedback file, which promote.py reads
        review.set_verdict(Path(asset["series_dir"]), asset["name"], TO_FEEDBACK[status], note)
    return record


# ------------------------------------------------------------------------------------------------ queries

def query(assets, kind=None, status=None, search=None, in_game=None):
    words = (search or "").lower().split()
    out = []
    for asset in assets:
        if kind and asset["kind"] != kind:
            continue
        if status and asset["status"] != status:
            continue
        if in_game is not None and asset["in_game"] != in_game:
            continue
        text = " ".join([asset["id"], asset["group"], asset["note"], asset.get("decision_note", ""), asset["location"]]).lower()
        if any(word not in text for word in words):
            continue
        out.append(asset)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    serve = commands.add_parser("serve", help="the page on 127.0.0.1")
    serve.add_argument("--port", type=int, default=8770)
    serve.add_argument("--no-browser", action="store_true")
    listing = commands.add_parser("list", help="assets, filtered")
    listing.add_argument("--kind", choices=KINDS)
    listing.add_argument("--status", choices=STATUSES)
    listing.add_argument("--search", help="words that must all appear (id, group, note, location)")
    listing.add_argument("--in-game", action="store_true", help="only what is in DemoProject/Assets")
    listing.add_argument("--json", action="store_true")
    setting = commands.add_parser("set", help="record a decision (the owner's: agents ask first)")
    setting.add_argument("asset")
    setting.add_argument("status", choices=STATUSES)
    setting.add_argument("--note", default="")
    args = parser.parse_args()
    if args.command == "serve":
        import server
        server.serve(args.port, not args.no_browser)
    elif args.command == "list":
        found = query(scan(), args.kind, args.status, args.search, True if args.in_game else None)
        if args.json:
            print(json.dumps(found, indent=2, ensure_ascii=False))
        else:
            for asset in found:
                print(f"{asset['status']:<9} {asset['id']:<44} {asset['location'] or '-'}  {asset['note'][:60]}")
            print(f"{len(found)} asset(s)")
    elif args.command == "set":
        try:
            print(set_decision(args.asset, args.status, args.note))
        except ValueError as error:
            sys.exit(str(error))


if __name__ == "__main__":
    sys.path.insert(0, str(HERE))
    main()
