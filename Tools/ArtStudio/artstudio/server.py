"""The studio's page and its JSON API, on 127.0.0.1 only. Serves the page, the pictures of the data home and
nothing else."""

from __future__ import annotations

import json
import re
import subprocess
import sys
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from . import runner, translate
from .jobs import JobQueue
from .store import Store, StoreError

PAGE = Path(__file__).resolve().parent / "page.html"
IMAGE_PATH = re.compile(r"^/img/([0-9]{8}-[0-9]{6}-[0-9a-f]{4})\.png$")


def editor_running() -> bool:
    if sys.platform != "darwin":
        return False
    try:
        return subprocess.run(["pgrep", "-x", "PenumbraEditor"], capture_output=True).returncode == 0
    except OSError:
        return False


class Studio:
    """What the handler needs: the configuration, the store, the queue and where the repository is."""

    def __init__(self, config: dict, store: Store, repo_root: Path, queue: JobQueue | None = None,
                 translator=translate.translate_pl_en):
        self.config = config
        self.store = store
        self.repo_root = Path(repo_root)
        self.queue = queue or JobQueue(config, store)
        self.translator = translator

    def state(self) -> dict:
        warnings = runner.problems(self.config)
        if editor_running():
            warnings.append("PenumbraEditor jest otwarty: generowanie będzie wolniejsze i może zabraknąć pamięci.")
        return {
            "version": self.config["version"],
            "kinds": self.config["kinds"],
            "models": {key: {"label": m["label"], "license": m["license"]} for key, m in self.config["models"].items()},
            "images": self.store.all(),
            "jobs": self.queue.snapshot(),
            "warnings": warnings,
            "home": str(self.store.home),
            "finals_dir": self.config["finals_dir"],
        }

    def post(self, path: str, body: dict) -> dict:
        if path == "/api/translate":
            return {"en": self.translator(body.get("text", ""))}
        if path in ("/api/generate", "/api/edit", "/api/variation"):
            params = dict(body, op=path.rsplit("/", 1)[1])
            job = self.queue.submit(params)
            if params["op"] == "generate":
                self.store.remember_prompt(params.get("kind", ""), params.get("prompt_pl", ""),
                                           params.get("prompt_en", ""))
            return job.to_json()
        if path == "/api/image":
            fields = {key: body[key] for key in ("favourite", "status", "note") if key in body}
            return self.store.update(body.get("id", ""), **fields)
        if path == "/api/final":
            return self.store.finalize(body.get("id", ""), body.get("name", ""), self.repo_root, self.config)
        if path == "/api/cancel":
            return self.queue.cancel(int(body.get("job", 0))).to_json()
        raise LookupError(path)


def make_handler(studio: Studio):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def _send(self, status, payload, content_type="application/json; charset=utf-8"):
            data = payload if isinstance(payload, bytes) else json.dumps(payload, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store" if content_type.startswith(("application", "text")) else
                             "max-age=86400")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path in ("/", "/index.html"):
                return self._send(HTTPStatus.OK, PAGE.read_bytes(), "text/html; charset=utf-8")
            if path == "/api/ping":
                return self._send(HTTPStatus.OK, {"ok": True, "tool": "artstudio"})
            if path == "/api/state":
                return self._send(HTTPStatus.OK, studio.state())
            match = IMAGE_PATH.match(path)
            if match:
                file = studio.store.path(match.group(1))
                if file.is_file():
                    return self._send(HTTPStatus.OK, file.read_bytes(), "image/png")
            return self._send(HTTPStatus.NOT_FOUND, {"error": "nie ma takiej strony"})

        def do_POST(self):
            try:
                length = int(self.headers.get("Content-Length", 0))
                body = json.loads(self.rfile.read(length) or b"{}")
                if not isinstance(body, dict):
                    raise StoreError("oczekiwano obiektu JSON")
                return self._send(HTTPStatus.OK, studio.post(self.path, body))
            except LookupError:
                return self._send(HTTPStatus.NOT_FOUND, {"error": "nie ma takiej operacji"})
            except (StoreError, translate.TranslationError, ValueError) as error:
                return self._send(HTTPStatus.BAD_REQUEST, {"error": str(error)})

    return Handler


def serve(studio: Studio, port: int) -> ThreadingHTTPServer:
    server = ThreadingHTTPServer(("127.0.0.1", port), make_handler(studio))
    server.daemon_threads = True
    return server
