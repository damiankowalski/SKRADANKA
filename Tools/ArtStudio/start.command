#!/bin/bash
# Pracownia (ArtStudio): double-click in Finder or run from a terminal. Starts the page's server in this window
# (Ctrl+C or closing the window stops it) and opens http://127.0.0.1:8770; if it already runs, only opens the page.
cd "$(dirname "$0")" || exit 1
PORT=8770
if curl -s --max-time 1 "http://127.0.0.1:$PORT/api/ping" | grep -q artstudio; then
	echo "Pracownia już działa: otwieram stronę."
	open "http://127.0.0.1:$PORT"
	exit 0
fi
PYTHON=../AssetGen/.venv/bin/python
if [ ! -x "$PYTHON" ]; then
	PYTHON=python3
	echo "Uwaga: brak Tools/AssetGen/.venv (mflux). Galeria działa, generowanie nie: Tools/AssetGen/setup.sh install."
fi
exec "$PYTHON" studio.py serve --port "$PORT"
