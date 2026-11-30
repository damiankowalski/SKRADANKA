"""The asset library's page: a local server on 127.0.0.1 (Tools/AssetLibrary/README.md). Standard library only.

GET /               the page (page.html)
GET /api/assets     every asset with its status (library.scan)
GET /file?path=...  a preview: an image or a sound inside the repository's asset folders, nothing else; revalidated
                    by its modification time (304), sounds in byte ranges (seeking, Safari)
POST /api/decision  {"id", "status", "note"}: the owner's decision (library.set_decision)
"""

import email.utils
import json
import mimetypes
import re
import threading
import webbrowser
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import library

HERE = Path(__file__).resolve().parent
# What the page may show: previews and sounds under these folders, of these types.
ALLOWED_ROOTS = ("docs/art", "DemoProject/Assets/Textures", "DemoProject/Assets/Audio", "Tools/AudioGen/out")
ALLOWED_TYPES = {".png": "image/png", ".jpg": "image/jpeg", ".wav": "audio/wav"}


def resolve_file(path, repo=library.REPO):
    """The file a preview path names, or None when it is outside the allowed folders or of another type."""
    if not path or "\\" in path or path.startswith("/"):
        return None
    target = (repo / path).resolve()
    try:
        relative = target.relative_to(repo.resolve()).as_posix()
    except ValueError:
        return None
    if target.suffix.lower() not in ALLOWED_TYPES or not target.is_file():
        return None
    if not any(relative == root or relative.startswith(root + "/") for root in ALLOWED_ROOTS):
        return None
    return target


def make_handler(scan=library.scan, decide=library.set_decision, repo=library.REPO):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def reply(self, status, body, content_type="application/json", headers=None):
            data = body if isinstance(body, bytes) else json.dumps(body, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(data)))
            for name, value in (headers or {"Cache-Control": "no-store"}).items():
                self.send_header(name, value)
            self.end_headers()
            self.wfile.write(data)

        def send_file(self, target):
            # The browser keeps previews and asks again only whether they changed (a regenerated thumbnail is new).
            stat = target.stat()
            modified = email.utils.formatdate(int(stat.st_mtime), usegmt=True)
            headers = {"Cache-Control": "no-cache", "Last-Modified": modified, "Accept-Ranges": "bytes"}
            since = self.headers.get("If-Modified-Since")
            if since:
                try:
                    if int(stat.st_mtime) <= email.utils.parsedate_to_datetime(since).timestamp():
                        self.send_response(HTTPStatus.NOT_MODIFIED)
                        for name, value in headers.items():
                            self.send_header(name, value)
                        self.end_headers()
                        return
                except (TypeError, ValueError):
                    pass
            content_type = ALLOWED_TYPES[target.suffix.lower()]
            size = stat.st_size
            match = re.fullmatch(r"bytes=(\d*)-(\d*)", self.headers.get("Range", "").strip())
            if match and (match.group(1) or match.group(2)):
                if match.group(1):
                    start = int(match.group(1))
                    end = min(int(match.group(2)), size - 1) if match.group(2) else size - 1
                else:
                    start, end = max(size - int(match.group(2)), 0), size - 1
                if start > end or start >= size:
                    return self.reply(HTTPStatus.REQUESTED_RANGE_NOT_SATISFIABLE, b"", content_type,
                                      {"Content-Range": f"bytes */{size}"})
                with open(target, "rb") as f:
                    f.seek(start)
                    data = f.read(end - start + 1)
                return self.reply(HTTPStatus.PARTIAL_CONTENT, data, content_type,
                                  {**headers, "Content-Range": f"bytes {start}-{end}/{size}"})
            return self.reply(HTTPStatus.OK, target.read_bytes(), content_type, headers)

        def do_GET(self):
            url = urlparse(self.path)
            if url.path in ("/", "/index.html"):
                return self.reply(HTTPStatus.OK, (HERE / "page.html").read_bytes(), "text/html; charset=utf-8")
            if url.path == "/api/assets":
                return self.reply(HTTPStatus.OK, {"assets": scan(), "statuses": list(library.STATUSES)})
            if url.path == "/file":
                target = resolve_file(parse_qs(url.query).get("path", [""])[0], repo)
                if target is None:
                    return self.reply(HTTPStatus.NOT_FOUND, {"error": "not found"})
                return self.send_file(target)
            return self.reply(HTTPStatus.NOT_FOUND, {"error": "not found"})

        def do_POST(self):
            if urlparse(self.path).path != "/api/decision":
                return self.reply(HTTPStatus.NOT_FOUND, {"error": "not found"})
            try:
                length = int(self.headers.get("Content-Length", 0))
                body = json.loads(self.rfile.read(min(length, 65536)) or b"{}")
                record = decide(str(body.get("id", "")), str(body.get("status", "")), str(body.get("note", "")))
            except (ValueError, json.JSONDecodeError) as error:
                return self.reply(HTTPStatus.BAD_REQUEST, {"error": str(error)})
            return self.reply(HTTPStatus.OK, record)

    return Handler


def serve(port=8770, open_browser=True):
    server = ThreadingHTTPServer(("127.0.0.1", port), make_handler())
    url = f"http://127.0.0.1:{server.server_address[1]}/"
    print(f"Asset library: {url}  (Ctrl+C to stop; decisions go to {library.DECISIONS.relative_to(library.REPO)})", flush=True)
    if open_browser:
        threading.Timer(0.5, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


mimetypes.init()
