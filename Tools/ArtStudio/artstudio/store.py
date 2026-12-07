"""The studio's pictures on disk: one PNG and one JSON per picture, outside the repository (the data home).

Every picture remembers where it came from: a new series (`generate`), an edit of another picture (`edit`) or a
variation of one (`variation`). A picture's `parent` and `root` make the versions of one work a tree; nothing is ever
deleted (a rejected picture only gets the status `rejected`). Saving a picture as final copies it into the game's
assets with its provenance (`finalize`)."""

from __future__ import annotations

import datetime
import json
import os
import re
import secrets
import shutil
from pathlib import Path

ID_PATTERN = re.compile(r"^[0-9]{8}-[0-9]{6}-[0-9a-f]{4}$")
NAME_PATTERN = re.compile(r"^[a-z0-9][a-z0-9_]{1,63}$")
STATUSES = ("", "later", "final", "rejected")
EDITABLE = ("favourite", "status", "note")


class StoreError(ValueError):
    """Bad input from the page or the command line: the message is shown to the user as it is."""


def now() -> str:
    return datetime.datetime.now().isoformat(timespec="seconds")


def new_id() -> str:
    return datetime.datetime.now().strftime("%Y%m%d-%H%M%S-") + secrets.token_hex(2)


def data_home(config: dict) -> Path:
    """ARTSTUDIO_HOME if set, else the configured default (~/AI/pracownia): the owner's work never lives in git."""
    value = os.environ.get("ARTSTUDIO_HOME") or config.get("data_home_default", "~/AI/pracownia")
    return Path(os.path.expanduser(value))


def png_size(path: Path) -> tuple[int, int]:
    """(width, height) from a PNG's header; (0, 0) when it is not a PNG."""
    with open(path, "rb") as file:
        head = file.read(24)
    if len(head) < 24 or head[:8] != b"\x89PNG\r\n\x1a\n":
        return 0, 0
    return int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")


class Store:
    def __init__(self, home: Path):
        self.home = Path(home)
        self.images = self.home / "images"
        self.images.mkdir(parents=True, exist_ok=True)

    # -------------------------------------------------------------------------------------------- pictures

    def path(self, image_id: str) -> Path:
        if not ID_PATTERN.match(image_id or ""):
            raise StoreError(f"nieprawidłowy identyfikator: {image_id!r}")
        return self.images / f"{image_id}.png"

    def get(self, image_id: str) -> dict:
        meta = self.path(image_id).with_suffix(".json")
        if not meta.is_file():
            raise StoreError(f"nie ma obrazu {image_id}")
        with open(meta, encoding="utf-8") as file:
            return json.load(file)

    def add(self, source_png: Path, record: dict) -> dict:
        """Moves a finished PNG into the store and writes its record; returns the record with id and file."""
        image_id = new_id()
        while self.path(image_id).exists():
            image_id = new_id()
        target = self.path(image_id)
        shutil.move(str(source_png), target)
        width, height = png_size(target)
        record = dict(record)
        record.update(id=image_id, file=target.name, width=width, height=height, created=now())
        record.setdefault("parent", None)
        record["root"] = self.get(record["parent"])["root"] if record["parent"] else image_id
        record.setdefault("favourite", False)
        record.setdefault("status", "")
        record.setdefault("note", "")
        self._write(record)
        return record

    def update(self, image_id: str, **fields) -> dict:
        record = self.get(image_id)
        for key, value in fields.items():
            if key not in EDITABLE:
                raise StoreError(f"pola {key} nie można zmieniać")
            if key == "favourite":
                value = bool(value)
            elif key == "status":
                if value not in STATUSES or value == "final":
                    raise StoreError("status: '', 'later' albo 'rejected' (gotowe zapisuje „Zapisz jako gotowe”)")
            else:
                value = str(value or "").strip()
            record[key] = value
        record["updated"] = now()
        self._write(record)
        return record

    def all(self) -> list[dict]:
        """Every picture, newest first."""
        records = []
        for meta in self.images.glob("*.json"):
            try:
                with open(meta, encoding="utf-8") as file:
                    records.append(json.load(file))
            except (OSError, json.JSONDecodeError):
                continue  # a half-written record from a killed process: the PNG stays, the page skips it
        records.sort(key=lambda r: (r.get("created", ""), r.get("id", "")), reverse=True)
        return records

    def lineage(self, image_id: str) -> list[dict]:
        """The picture's ancestors from its first version down to it, oldest first."""
        chain = [self.get(image_id)]
        while chain[0].get("parent"):
            chain.insert(0, self.get(chain[0]["parent"]))
        return chain

    def _write(self, record: dict) -> None:
        meta = self.path(record["id"]).with_suffix(".json")
        temporary = meta.with_suffix(".json.tmp")
        temporary.write_text(json.dumps(record, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        os.replace(temporary, meta)

    # -------------------------------------------------------------------------------------------- prompts

    def remember_prompt(self, kind: str, prompt_pl: str, prompt_en: str) -> None:
        line = json.dumps({"t": now(), "kind": kind, "pl": prompt_pl, "en": prompt_en}, ensure_ascii=False)
        with open(self.home / "prompts.jsonl", "a", encoding="utf-8") as file:
            file.write(line + "\n")

    # -------------------------------------------------------------------------------------------- final

    def finalize(self, image_id: str, name: str, repo_root: Path, config: dict) -> dict:
        """Copies the picture into the game's assets as <finals_dir>/<name>.png with <name>.json beside it (where
        every step of it came from: models, revisions, licences, prompts, seeds) and marks it final."""
        if not NAME_PATTERN.match(name or ""):
            raise StoreError("nazwa: małe litery, cyfry i _, od 2 do 64 znaków, np. portret_burmistrza")
        record = self.get(image_id)
        folder = Path(repo_root) / config["finals_dir"]
        target = folder / f"{name}.png"
        provenance_path = folder / f"{name}.json"
        if provenance_path.is_file():
            with open(provenance_path, encoding="utf-8") as file:
                if json.load(file).get("source_id") != image_id:
                    raise StoreError(f"{name} już istnieje w grze (inny obraz): wybierz inną nazwę")
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(self.path(image_id), target)
        provenance = {
            "tool": "Tools/ArtStudio",
            "name": name,
            "source_id": image_id,
            "kind": record.get("kind"),
            "width": record.get("width"),
            "height": record.get("height"),
            "date": now(),
            "steps": [self._provenance_step(step, config) for step in self.lineage(image_id)],
        }
        provenance_path.write_text(json.dumps(provenance, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        relative = target.relative_to(repo_root).as_posix()
        record.update(status="final", final={"name": name, "path": relative, "date": provenance["date"]})
        record["updated"] = now()
        self._write(record)
        return record

    @staticmethod
    def _provenance_step(record: dict, config: dict) -> dict:
        model = config["models"].get(record.get("model"), {})
        step = {
            "op": record.get("op"),
            "model": model.get("id", record.get("model")),
            "revision": model.get("revision"),
            "license": model.get("license"),
            "prompt": record.get("prompt"),
            "prompt_pl": record.get("prompt_pl"),
            "seed": record.get("seed"),
            "steps": record.get("steps"),
            "quantize": record.get("quantize"),
            "width": record.get("width"),
            "height": record.get("height"),
        }
        if record.get("strength") is not None:
            step["strength"] = record["strength"]
        return step
