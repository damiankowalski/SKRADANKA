"""Turning a request from the page or the command line into one mflux run, and its pictures into the store.

mflux runs as its own process (AssetGen's environment, `config.json`'s `mflux_bin`): every seed of a series in one
run, so the model loads once, and the memory is all given back when it exits. Only one model runs on the Mac at a
time (16 GB): the page's queue and the command line take the same lock file in the data home, so a command-line run
waits for the page's job and the other way round. The models are read from the pinned revisions in the Hugging Face
cache, offline: the studio never downloads anything."""

from __future__ import annotations

import json
import os
import random
import re
import shutil
import subprocess
import sys
from pathlib import Path

from .store import Store, StoreError

HERE = Path(__file__).resolve().parent.parent
MAX_VARIANTS = 8
STEP_PATTERN = re.compile(r"(\d+)/(\d+) \[")


def hf_home(config: dict) -> Path:
    value = os.environ.get("HF_HOME") or config.get("hf_home_default", "~/AI/huggingface")
    return Path(os.path.expanduser(value))


def model_path(config: dict, key: str) -> Path:
    model = config["models"][key]
    folder = "models--" + model["id"].replace("/", "--")
    return hf_home(config) / "hub" / folder / "snapshots" / model["revision"]


def saved_model(config: dict, key: str) -> Path | None:
    """A copy of the model already quantized by `mflux-save` (loads in a fraction of the time and memory), used
    only when it was saved from the pinned revision at the configured precision."""
    model = config["models"][key]
    if not model.get("saved"):
        return None
    path = Path(os.path.expanduser(model["saved"]))
    try:
        info = json.loads((path / "mflux_model.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    upstream = info.get("upstream") or {}
    if upstream.get("repo_id") != model["id"] or upstream.get("revision") != model["revision"] or \
            info.get("quantize") != model["quantize"]:
        return None
    return path


def model_args(config: dict, key: str) -> list[str]:
    model = config["models"][key]
    saved = saved_model(config, key)
    if saved:
        return ["--model", str(saved), "--base-model", model["base_model"]]
    return ["--model", str(model_path(config, key)), "--base-model", model["base_model"], "-q", str(model["quantize"])]


def mflux_bin(config: dict) -> Path:
    value = os.environ.get("ARTSTUDIO_MFLUX_BIN") or config["mflux_bin"]
    path = Path(os.path.expanduser(value))
    return path if path.is_absolute() else (HERE / path).resolve()


def kind_of(config: dict, kind_id: str) -> dict:
    for kind in config["kinds"]:
        if kind["id"] == kind_id:
            return kind
    raise StoreError(f"nie ma rodzaju {kind_id!r}")


def problems(config: dict) -> list[str]:
    """What stops generation on this machine, in Polish for the page; empty when everything is in place."""
    found = []
    if sys.platform != "darwin" and not os.environ.get("ARTSTUDIO_MFLUX_BIN"):
        found.append("Generowanie działa tylko na Macu z Apple Silicon (mflux); galeria działa wszędzie.")
        return found
    if not (mflux_bin(config) / config["models"]["z-image-turbo"]["generate"]).exists():
        found.append(f"Brak mflux w {mflux_bin(config)}: najpierw Tools/AssetGen/setup.sh install (zapytaj o zgodę).")
    for key, model in config["models"].items():
        if not os.environ.get("ARTSTUDIO_MFLUX_BIN") and not model_path(config, key).is_dir() and \
                not saved_model(config, key):
            found.append(f"Brak modelu {model['label']} (rewizja {model['revision'][:8]}) w {hf_home(config)}.")
    return found


def sentence(text: str, suffix: str) -> str:
    """The user's text, closed with a full stop when it has none, then the suffix."""
    text = text.strip()
    if suffix and text and text[-1] not in ".!?":
        text += "."
    return f"{text} {suffix}".strip()


def _seeds(params: dict) -> list[int]:
    try:
        variants = int(params.get("variants") or 1)
    except (TypeError, ValueError) as error:
        raise StoreError("liczba wariantów musi być liczbą") from error
    if not 1 <= variants <= MAX_VARIANTS:
        raise StoreError(f"od 1 do {MAX_VARIANTS} wariantów naraz")
    seed = params.get("seed")
    if seed in (None, ""):
        seed = random.randint(1, 2 ** 31 - MAX_VARIANTS)
    try:
        seed = int(seed)
    except (TypeError, ValueError) as error:
        raise StoreError("seed musi być liczbą") from error
    return [seed + index for index in range(variants)]


def prepare(params: dict, config: dict, store: Store) -> dict:
    """Checks a request and turns it into a run: the command's arguments and the record each picture gets.
    Raises StoreError with a message for the user."""
    op = params.get("op")
    prompt_pl = (params.get("prompt_pl") or "").strip()
    prompt_en = (params.get("prompt_en") or "").strip()
    seeds = _seeds(params)
    if op == "generate":
        kind = kind_of(config, params.get("kind") or "free")
        if not prompt_en:
            raise StoreError("opis po angielsku jest pusty (przetłumacz albo wpisz go)")
        style = kind["style"] if params.get("style", True) else ""
        prompt = sentence(prompt_en, style)
        key = kind["model"]
        model = config["models"][key]
        width = int(params.get("width") or kind["width"])
        height = int(params.get("height") or kind["height"])
        if width % 16 or height % 16 or not (256 <= width <= 2048 and 256 <= height <= 2048):
            raise StoreError("szerokość i wysokość: wielokrotności 16, od 256 do 2048")
        args = [model["generate"], "--width", str(width), "--height", str(height)]
        record = {"op": op, "kind": kind["id"], "parent": None, "style": bool(style)}
    elif op in ("edit", "variation"):
        source = store.get(params.get("source") or "")
        if op == "edit":
            if not prompt_en:
                raise StoreError("napisz, co zmienić")
            key = config["edit_model"]
            model = config["models"][key]
            prompt = sentence(prompt_en, config["edit_suffix"])
            args = [model["edit"], "--image-paths", str(store.path(source["id"]))]
            record = {"op": op, "kind": source.get("kind"), "parent": source["id"]}
        else:
            key = "z-image-turbo"  # image to image of any picture, edited ones included
            model = config["models"][key]
            prompt = (params.get("prompt") or source.get("prompt") or "").strip()
            if not prompt:
                raise StoreError("obraz nie ma opisu, z którego można zrobić warianty")
            try:
                strength = float(params.get("strength", 0.5))
            except (TypeError, ValueError) as error:
                raise StoreError("podobieństwo musi być liczbą od 0.1 do 0.9") from error
            if not 0.1 <= strength <= 0.9:
                raise StoreError("podobieństwo: od 0.1 do 0.9")
            args = [model["generate"], "--image-path", str(store.path(source["id"])),
                    "--image-strength", f"{strength:g}",
                    "--width", str(source["width"]), "--height", str(source["height"])]
            record = {"op": op, "kind": source.get("kind"), "parent": source["id"], "strength": strength}
            prompt_pl = prompt_pl or source.get("prompt_pl", "")
            prompt_en = prompt_en or source.get("prompt_en", "")
    else:
        raise StoreError(f"nieznana operacja {op!r}")
    steps = int(params.get("steps") or model["steps"])
    if not 1 <= steps <= 50:
        raise StoreError("kroki: od 1 do 50")
    args += [*model_args(config, key), "--steps", str(steps), "--prompt", prompt,
             "--seed", *[str(seed) for seed in seeds]]
    record.update(model=key, prompt=prompt, prompt_pl=prompt_pl, prompt_en=prompt_en, steps=steps,
                  quantize=model["quantize"])
    return {"op": op, "args": args, "seeds": seeds, "record": record,
            "label": _label(op, prompt_pl or prompt_en, len(seeds))}


def _label(op: str, text: str, count: int) -> str:
    names = {"generate": "Seria", "edit": "Edycja", "variation": "Warianty"}
    short = text if len(text) <= 60 else text[:57] + "..."
    return f"{names[op]} ×{count}: {short}"


class ModelLock:
    """One model at a time on the Mac: an exclusive lock on a file in the data home, held while mflux runs."""

    def __init__(self, home: Path):
        self.path = Path(home) / ".model.lock"
        self.file = None

    def __enter__(self):
        self.file = open(self.path, "a+")
        if os.name == "posix":
            import fcntl
            fcntl.flock(self.file, fcntl.LOCK_EX)
        return self

    def __exit__(self, *exc):
        if os.name == "posix":
            import fcntl
            fcntl.flock(self.file, fcntl.LOCK_UN)
        self.file.close()
        return False


def execute(run: dict, config: dict, store: Store, on_line=None, on_process=None, cancelled=lambda: False) -> list[dict]:
    """Runs mflux for a prepared run and adds its pictures to the store; returns their records.
    on_line(text) gets the program's output line by line, on_process(popen) the process (so it can be stopped)."""
    work = store.home / "tmp" / os.urandom(4).hex()
    work.mkdir(parents=True)
    args = list(run["args"])
    args[0] = str(mflux_bin(config) / args[0])
    args += ["--output", str(work / "out.png")]
    env = dict(os.environ, HF_HOME=str(hf_home(config)), HF_HUB_OFFLINE="1", PYTHONUNBUFFERED="1")
    try:
        with ModelLock(store.home):
            if cancelled():
                raise StoreError("zatrzymano")
            with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=work, env=env) as process:
                if on_process:
                    on_process(process)
                buffer = b""
                while chunk := process.stdout.read1(4096):
                    buffer += chunk
                    *lines, buffer = re.split(rb"[\r\n]", buffer)
                    for line in lines:
                        if line.strip() and on_line:
                            on_line(line.decode("utf-8", "replace").strip())
                code = process.wait()
        if cancelled():
            raise StoreError("zatrzymano")
        if code != 0:
            raise StoreError(f"mflux zakończył się kodem {code} (szczegóły w logu)")
        records = []
        for seed in run["seeds"]:
            output = work / ("out.png" if len(run["seeds"]) == 1 else f"out_seed_{seed}.png")
            if not output.is_file():
                raise StoreError(f"mflux nie zapisał obrazu dla seeda {seed}")
            records.append(store.add(output, dict(run["record"], seed=seed)))
        return records
    finally:
        shutil.rmtree(work, ignore_errors=True)


def progress(line: str) -> tuple[int, int] | None:
    """(step, steps) from one of mflux's progress lines."""
    found = STEP_PATTERN.findall(line)
    if not found:
        return None
    step, steps = found[-1]
    return int(step), int(steps)
