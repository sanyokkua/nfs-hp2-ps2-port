#!/bin/bash
# SPDX-License-Identifier: MIT
# The library the game is built with, for macOS 15 and later, into build/deps (or $1): lib/libSDL3.0.dylib, include/SDL3 and
# share/licenses. Needs cmake, ninja and curl.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PREFIX="$(mkdir -p "${1:-$ROOT/build/deps}" && cd "${1:-$ROOT/build/deps}" && pwd -P)"
TARGET=15.0
"$ROOT/tools/build_deps.sh" --sdl3-only "$PREFIX"      # the kit's
f="$PREFIX/lib/libSDL3.0.dylib"
codesign -v "$f" || { echo "deps.sh: $f has a broken signature" >&2; exit 1; }
m="$(otool -l "$f" | awk '/LC_BUILD_VERSION/{b=1} b&&/minos/{print $2; b=0}' | sort -u | head -1)"
awk -v m="$m" -v t="$TARGET" 'BEGIN { exit !(m + 0 <= t + 0) }' || { echo "deps.sh: $f needs macOS $m (> $TARGET)" >&2; exit 1; }
echo "deps: $PREFIX (SDL3 for macOS $m+)" >&2
