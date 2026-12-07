#!/usr/bin/env python3
"""ArtStudio ("Pracownia"): pictures for the game made by the owner on a local page or by an agent on the command
line, into one gallery (Tools/ArtStudio/README.md).

    studio.py serve [--port 8770] [--no-browser]       # the page, http://127.0.0.1:8770
    studio.py generate --kind painting --pl "..." [--en "..."] [--variants 4] [--seed N] [--no-style]
    studio.py edit <id> --pl "dodaj kota na stole" [--variants 2]
    studio.py variation <id> [--strength 0.5] [--variants 4]
    studio.py final <id> <name>                         # into DemoProject/Assets/Textures/Pictures/<name>.png
    studio.py list [--favourites] [--limit 20]
    studio.py kinds

Command-line runs wait for the page's job (one model at a time) and print each new picture's id and file."""

import argparse
import json
import sys
import threading
import webbrowser
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from artstudio import runner, translate  # noqa: E402
from artstudio.store import Store, StoreError, data_home  # noqa: E402


def load_config() -> dict:
    with open(HERE / "config.json", encoding="utf-8") as file:
        return json.load(file)


def english(args) -> str:
    if args.en:
        return args.en
    if not args.pl:
        return ""
    text = translate.translate_pl_en(args.pl)
    print(f"EN: {text}")
    return text


def run_inline(params: dict, config: dict, store: Store) -> int:
    run = runner.prepare(params, config, store)
    print(run["label"])
    last = [None]

    def on_line(text):
        found = runner.progress(text)
        if found and found != last[0] and found[0] == found[1]:
            print(f"  krok {found[0]}/{found[1]}")
        last[0] = found or last[0]
        if "Image saved" in text or "rror" in text:
            print("  " + text)

    for record in runner.execute(run, config, store, on_line=on_line):
        print(f"{record['id']}  seed {record['seed']}  {store.path(record['id'])}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    serve = sub.add_parser("serve")
    serve.add_argument("--port", type=int)
    serve.add_argument("--no-browser", action="store_true")
    for name in ("generate", "edit", "variation"):
        command = sub.add_parser(name)
        if name == "generate":
            command.add_argument("--kind", default="free")
            command.add_argument("--no-style", action="store_true")
            command.add_argument("--width", type=int)
            command.add_argument("--height", type=int)
        else:
            command.add_argument("id")
        if name == "variation":
            command.add_argument("--strength", type=float, default=0.5)
        command.add_argument("--pl", default="")
        command.add_argument("--en", default="")
        command.add_argument("--variants", type=int, default=1 if name == "edit" else 4)
        command.add_argument("--seed", type=int)
        command.add_argument("--steps", type=int)
    final = sub.add_parser("final")
    final.add_argument("id")
    final.add_argument("name")
    listing = sub.add_parser("list")
    listing.add_argument("--favourites", action="store_true")
    listing.add_argument("--limit", type=int, default=20)
    sub.add_parser("kinds")
    args = parser.parse_args()

    config = load_config()
    store = Store(data_home(config))
    try:
        if args.command == "serve":
            from artstudio.server import Studio, serve as make_server
            port = args.port or config["port"]
            server = make_server(Studio(config, store, REPO_ROOT), port)
            url = f"http://127.0.0.1:{port}"
            print(f"Pracownia: {url}  (dane: {store.home}; Ctrl+C zatrzymuje)")
            if not args.no_browser:
                threading.Timer(0.5, webbrowser.open, (url,)).start()
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                print("\nZatrzymano.")
            return 0
        if args.command in ("generate", "edit", "variation"):
            params = {"op": args.command, "prompt_pl": args.pl, "prompt_en": english(args),
                      "variants": args.variants, "seed": args.seed, "steps": args.steps}
            if args.command == "generate":
                params.update(kind=args.kind, style=not args.no_style, width=args.width, height=args.height)
                store.remember_prompt(args.kind, args.pl, params["prompt_en"])
            else:
                params["source"] = args.id
            if args.command == "variation":
                params["strength"] = args.strength
            return run_inline(params, config, store)
        if args.command == "final":
            record = store.finalize(args.id, args.name, REPO_ROOT, config)
            print(f"{record['final']['path']}  (+ {Path(record['final']['path']).with_suffix('.json').name})")
            return 0
        if args.command == "list":
            records = [r for r in store.all() if r.get("favourite") or not args.favourites][:args.limit]
            for r in records:
                mark = ("⭐" if r.get("favourite") else "  ") + (r.get("status") or "").ljust(8)
                print(f"{r['id']} {mark} {r.get('op'):9} {r.get('kind') or '':9} {r.get('prompt_en') or ''}"[:160])
            return 0
        if args.command == "kinds":
            for kind in config["kinds"]:
                print(f"{kind['id']:10} {kind['width']}x{kind['height']}  {kind['label']}")
            return 0
    except (StoreError, translate.TranslationError) as error:
        print(f"Błąd: {error}", file=sys.stderr)
        return 1
    return 1


if __name__ == "__main__":
    sys.exit(main())
