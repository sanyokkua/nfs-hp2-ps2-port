#!/bin/bash
# SPDX-License-Identifier: MIT
# The app's icon, drawn by mac/icon/draw_icon.swift -> <out .icns>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:?usage: tools/make_icon.sh <out .icns>}"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/hp2icon.XXXXXX")"; trap 'rm -rf "$WORK"' EXIT
SET="$WORK/hp2.iconset"; mkdir "$SET"
swift "$ROOT/mac/icon/draw_icon.swift" "$WORK/icon.png"
for size in 16 32 128 256 512; do
  sips -z $size $size "$WORK/icon.png" --out "$SET/icon_${size}x${size}.png" >/dev/null
  sips -z $((size * 2)) $((size * 2)) "$WORK/icon.png" --out "$SET/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$SET" -o "$OUT"
