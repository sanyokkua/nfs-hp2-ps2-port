#!/bin/bash
# SPDX-License-Identifier: MIT
# The players' DMG holds nothing of the game, and everything the installer needs.   tests/dmg_no_game_code.sh <dmg>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DMG="${1:?usage: $0 <dmg>}"
AT="$(mktemp -d "${TMPDIR:-/tmp}/hp2dmg.XXXXXX")"
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$AT" "$DMG"
trap 'hdiutil detach -quiet "$AT"; rmdir "$AT"' EXIT
if python3 -IB "$ROOT/tests/dmg_contents.py" "$AT" "$ROOT/game/extracted"; then echo "dmg_no_game_code: PASS ($DMG)"
else echo "dmg_no_game_code: FAILED"; exit 1; fi
