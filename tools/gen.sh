#!/bin/bash
# SPDX-License-Identifier: MIT
# The game's program and its sound driver as C++ (engine/work/recomp/gen), from game/extracted (tools/install_disc.sh).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
GAME="${GAME:-$ROOT/game/extracted}"
SHA=$(shasum -a 1 "$GAME/data/SLUS_203.62" | cut -d' ' -f1)
[ "$SHA" = 6397d4425d55056678ed5a405cc81542f7d4d2ee ] || { echo "SLUS_203.62 is not USA SLUS-20362 v1.00 ($SHA)"; exit 1; }
GEN=engine/work/recomp/gen
python3 -I engine/ps2/translate/ee.py --elf "$GAME/data/SLUS_203.62" --game games/hp2/program.txt --out "$GEN"
python3 -I engine/ps2/translate/iop.py --irx "$GAME/NFSHP2/IRX253/STREAM.IRX" --out "$GEN"
