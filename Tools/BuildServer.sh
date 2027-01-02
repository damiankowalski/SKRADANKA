#!/bin/sh
# Builds the duel's dedicated server alone (docs/Multiplayer.md, "The server alone"): no window, no graphics, no sound, no Vulkan SDK.
# Usage: Tools/BuildServer.sh [output folder]   (default: build/server). Output: <folder>/bin/PenumbraServer.
# Needs CMake 3.28, Ninja and a C++20 compiler with <format> (clang 17 with libc++, GCC 13). FETCHCONTENT_BASE_DIR: where the
# third-party sources are kept (default: <folder>/_deps).
set -e
cd "$(dirname "$0")/.."
folder="${1:-build/server}"
cmake -S . -B "$folder" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPENUMBRA_SERVER_ONLY=ON ${FETCHCONTENT_BASE_DIR:+-DFETCHCONTENT_BASE_DIR="$FETCHCONTENT_BASE_DIR"}
cmake --build "$folder"
